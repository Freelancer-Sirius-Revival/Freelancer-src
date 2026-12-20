// The material classes of Shading.dll: parameter schemas and property tables, bind, submit and
// teardown of every material type through the fixed-function pipeline, and the render-state tables
// they apply. Declared in Material.h; BatchedMaterial is in BatchedMaterial.cpp.
//
// Retail: Shading.dll, Src\Shading\Materials\AtmosphereMaterial.cpp.

#include "Material.h"
#include "Decomp/BitCast.h"
#include "MaterialAnimation.h"
#include "MaterialLibrary.h"
#include "EngBase/EngBase.h"
#include "Render/Slots.h"
#include "Render/FvfSize.h"

#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>

// Constants local to this file.
namespace
{
    // A texture block's wrap mode (TexBlock::Flags): this mode and every higher one select
    // texture coordinate set (mode - WRAP_MODE_COORD_SET_0); lower modes use set 0.
    constexpr unsigned long WRAP_MODE_COORD_SET_0 = 4;
    // A texture block's address mode (TexBlock::AddressU, AddressV) is the D3DTEXTUREADDRESS
    // value less D3DTADDRESS_WRAP.
    constexpr unsigned long ADDRESS_MODE_CLAMP = D3DTADDRESS_CLAMP - D3DTADDRESS_WRAP;

    // The "Dt_flags" word: the U address mode in bits 0..1, the V address mode in bits 2..3,
    // the wrap mode in bits 4..7.
    constexpr unsigned long DT_FLAGS_ADDRESS_U_SHIFT = 0;
    constexpr unsigned long DT_FLAGS_ADDRESS_V_SHIFT = 2;
    constexpr unsigned long DT_FLAGS_WRAP_SHIFT = 4;
    constexpr unsigned long DT_FLAGS_ADDRESS_FIELD = 0x3; // an address mode, shifted down
    constexpr unsigned long DT_FLAGS_WRAP_FIELD = 0xF;    // the wrap mode, shifted down
    constexpr unsigned long DT_FLAGS_ADDRESS_U_MASK = DT_FLAGS_ADDRESS_FIELD << DT_FLAGS_ADDRESS_U_SHIFT;
    constexpr unsigned long DT_FLAGS_ADDRESS_V_MASK = DT_FLAGS_ADDRESS_FIELD << DT_FLAGS_ADDRESS_V_SHIFT;
    constexpr unsigned long DT_FLAGS_WRAP_MASK = DT_FLAGS_WRAP_FIELD << DT_FLAGS_WRAP_SHIFT;

    // The texture name of a texture block without a texture.
    const char NO_TEXTURE_NAME[] = "(None)";

    // Schema values of the detail tile rates: the default and the range (all finite floats).
    const float DEFAULT_TILE_RATE = 4.0f;
    const float FLOAT_LOWEST = -FLT_MAX;
    const float FLOAT_HIGHEST = FLT_MAX;

    // Alpha test references. The single pass material draws texels with alpha above half. The
    // first of two detail passes draws texels with alpha below MASK_FIRST_PASS_ALPHA_REFERENCE,
    // the second pass texels with alpha above MASK_SECOND_PASS_ALPHA_REFERENCE.
    constexpr unsigned long SINGLE_PASS_ALPHA_REFERENCE = 0x80;
    constexpr unsigned long MASK_FIRST_PASS_ALPHA_REFERENCE = 0xFE;
    constexpr unsigned long MASK_SECOND_PASS_ALPHA_REFERENCE = 1;

    // One texture coordinate pair of a vertex stream.
    constexpr unsigned long UV_SIZE = 2 * sizeof(float);
} // namespace

// Helpers local to this file.
namespace
{
    // State tables: zero-terminated {state, value} pairs (render-state or
    // texture-stage-state).
    const unsigned long DETAIL_2PASS_RS_OPAQUE[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long DETAIL_2PASS_RS_BLEND[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long DETAIL_2PASS_TSS_DIFFUSE[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long DETAIL_2PASS_TSS_DETAIL[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long DETAIL_2PASS_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long ILLUM_DETAIL_RS_OPAQUE[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long ILLUM_DETAIL_RS_BLEND[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long ILLUM_DETAIL_TSS_DIFFUSE[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long ILLUM_DETAIL_TSS_DETAIL[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long ILLUM_DETAIL_TSS_TEXTURE[] = {
        D3DTSS_COLOROP, D3DTOP_SELECTARG1, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long ILLUM_DETAIL_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long MASKED_DETAIL_RS_OPAQUE[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long MASKED_DETAIL_RS_BLEND[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long MASKED_DETAIL_TSS_DIFFUSE[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long MASKED_DETAIL_TSS_DETAIL[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long MASKED_DETAIL_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};

    const unsigned long DETAIL_MAP_RS_OPAQUE[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long DETAIL_MAP_TSS_DIFFUSE[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long DETAIL_MAP_TSS_DETAIL[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long DETAIL_MAP_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};

    // State tables for the material Bind callbacks.
    const unsigned long LIGHT_MAP_RS_NO_VERTEX_COLOR[] = {
        D3DRS_COLORVERTEX, FALSE, 0, 0};
    const unsigned long LIGHT_MAP_TSS_TEXTURE[] = {
        D3DTSS_COLOROP, D3DTOP_SELECTARG1, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long LIGHT_MAP_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long LIGHT_MAP_RS_MULTIPLY[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_DESTCOLOR, D3DRS_DESTBLEND, D3DBLEND_ZERO, 0, 0};

    const unsigned long SINGLE_PASS_TSS_DIFFUSE[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long SINGLE_PASS_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long SINGLE_PASS_RS_BLEND[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long SINGLE_PASS_RS_OPAQUE[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};

    const unsigned long BT_DETAIL_RS_OPAQUE[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long BT_DETAIL_TSS_DIFFUSE[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long BT_DETAIL_TSS_DETAIL[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long BT_DETAIL_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};

    const unsigned long DC_DT_ET_RS_OPAQUE[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0, 0};
    const unsigned long DC_DT_ET_TSS_DIFFUSE[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long DC_DT_ET_TSS_EMISSIVE[] = {
        D3DTSS_COLOROP, D3DTOP_ADD, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long DC_DT_ET_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};

    const unsigned long EC_ET_TSS_EMISSIVE[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long EC_ET_TSS_DISABLE[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    const unsigned long EC_ET_RS_ADDITIVE[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_ONE, D3DRS_DESTBLEND, D3DBLEND_ONE, 0, 0};

    // One texture block, four calls.
    // Retail: 0x06eb7120
    void BindDetailTexture(IRenderPipeline* pipeline, const TexBlock& block,
                           unsigned long stage)
    {
        pipeline->SetTextureStageTexture((int)stage,
                                        (void*)(block.Frame.Handle));
        pipeline->SetTextureStageState((int)stage, D3DTSS_TEXCOORDINDEX,
                                      block.Flags >= WRAP_MODE_COORD_SET_0
                                          ? block.Flags - WRAP_MODE_COORD_SET_0 : 0);
        pipeline->SetTextureStageState((int)stage, D3DTSS_ADDRESSU, block.AddressU + D3DTADDRESS_WRAP);
        pipeline->SetTextureStageState((int)stage, D3DTSS_ADDRESSV, block.AddressV + D3DTADDRESS_WRAP);
    }

    void ApplyDetailTable(IRenderPipeline* pipeline, const unsigned long* table,
                          bool textureStage, unsigned long stage)
    {
        for (unsigned long index = 0; table[index] != 0; index += 2)
        {
            if (textureStage)
                pipeline->SetTextureStageState((int)stage, table[index], table[index + 1]);
            else
                pipeline->SetRenderState((D3DRENDERSTATETYPE)table[index], table[index + 1]);
        }
    }

    void BindMaterialAndContext(IRenderPipeline* pipeline, const D3DMATERIAL8* material,
                                MaterialSubmitContext* context)
    {
        pipeline->SetMaterial(material);
        if (context != nullptr)
        {
            const RpVertexSrcDesc* source = (context)->SourceVertices;
            if (source != nullptr && source->Diffuse.Base != nullptr)
                pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
        }
    }

    void SetDetailTileTransform(IRenderPipeline* pipeline, float tileRate)
    {
        // Only the two scale elements are written after the zero fill.
        float matrix[UV_MATRIX_ELEMENTS] = {};
        matrix[UV_MATRIX_U_SCALE] = tileRate;
        matrix[UV_MATRIX_V_SCALE] = tileRate;
        pipeline->SetTextureStageTransform(1, matrix);
    }
} // namespace

// m_DetailPassCount is the pass count, m_DetailSecondStageVerified the stage-1 check.
// Retail: 0x06eb71f0
bool CDetailMap2PassMaterial::ApplyDetailPassState(unsigned long pass)
{
    if (m_DetailPassCount == 1)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        ApplyDetailTable(m_Pipeline, DETAIL_2PASS_TSS_DIFFUSE, true, 0);
        ApplyDetailTable(m_Pipeline, DETAIL_2PASS_TSS_DISABLE, true, 1);
        ApplyDetailTable(m_Pipeline, DETAIL_2PASS_RS_OPAQUE, false, 0);
        return true;
    }
    if (pass == 0)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        ApplyDetailTable(m_Pipeline, DETAIL_2PASS_TSS_DIFFUSE, true, 0);
        unsigned long disabledStage = 1;
        if (m_DetailSecondStageVerified)
        {
            BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
            ApplyDetailTable(m_Pipeline, DETAIL_2PASS_TSS_DETAIL, true, 1);
            m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
            m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
            SetDetailTileTransform(m_Pipeline, m_DetailTileRate0);
            disabledStage = 2;
        }
        ApplyDetailTable(m_Pipeline, DETAIL_2PASS_TSS_DISABLE, true, disabledStage);
        ApplyDetailTable(m_Pipeline, DETAIL_2PASS_RS_OPAQUE, false, 0);
    }
    else if (pass == 1 && m_DetailSecondStageVerified)
    {
        ApplyDetailTable(m_Pipeline, DETAIL_2PASS_TSS_DISABLE, true, 1);
        ApplyDetailTable(m_Pipeline, DETAIL_2PASS_RS_BLEND, false, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    }
    return true;
}

// No pass-count test; pass 1 always uses the third block.
// Retail: 0x06eb9b10
bool CIllumDetailMapMaterial::ApplyIllumDetailPassState(unsigned long pass)
{
    if (pass == 0)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_TSS_DIFFUSE, true, 0);
        unsigned long disabledStage = 1;
        if (m_DetailSecondStageVerified)
        {
            BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
            ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_TSS_DETAIL, true, 1);
            m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
            m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
            SetDetailTileTransform(m_Pipeline, m_DetailTileRate0);
            disabledStage = 2;
        }
        ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_TSS_DISABLE, true, disabledStage);
        ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_RS_OPAQUE, false, 0);
    }
    else if (pass == 1)
    {
        ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_TSS_TEXTURE, true, 0);
        ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_TSS_DETAIL, true, 1);
        ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_TSS_DISABLE, true, 2);
        ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_RS_BLEND, false, 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[2], 1);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        SetDetailTileTransform(m_Pipeline, m_DetailTileRate1);
    }
    return true;
}

// A pass count of 1 ignores the requested pass.
// Retail: 0x06ebb890
bool CMasked2DetailMapMaterial::ApplyMaskedDetailPassState(unsigned long pass)
{
    if (m_DetailPassCount == 1)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_TSS_DIFFUSE, true, 0);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_TSS_DISABLE, true, 1);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_RS_OPAQUE, false, 0);
        return true;
    }
    if (pass == 0)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_TSS_DIFFUSE, true, 0);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_TSS_DETAIL, true, 1);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_TSS_DISABLE, true, 2);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_RS_OPAQUE, false, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        SetDetailTileTransform(m_Pipeline, m_DetailTileRate0);
    }
    else if (pass == 1)
    {
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_TSS_DETAIL, true, 1);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_TSS_DISABLE, true, 2);
        ApplyDetailTable(m_Pipeline, MASKED_DETAIL_RS_BLEND, false, 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[2], 1);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        SetDetailTileTransform(m_Pipeline, m_DetailTileRate1);
    }
    return true;
}

// Constants local to this file.
namespace
{
    // Atmosphere and Nebula share each texture-stage table.
    const unsigned long ATMOSPHERE_NEBULA_TSS0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0, 0};
    const unsigned long ATMOSPHERE_NEBULA_TSS1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0, 0};
    // The render-state tables of Atmosphere and Nebula.
    const unsigned long ATMOSPHERE_RS[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    const unsigned long NEBULA_RS[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_ONE, 0, 0};
} // namespace

// Clears only the metadata, the tags and the first payload words.
// Retail: 0x06eb2a60
ShadingPropertyRecord* ShadingPropertyRecord::Construct()
{
    Current.Type = MATERIAL_PARAM_NONE;
    Current.Payload0 = 0;
    Minimum.Type = MATERIAL_PARAM_NONE;
    Minimum.Payload0 = 0;
    Maximum.Type = MATERIAL_PARAM_NONE;
    Maximum.Payload0 = 0;
    Flags = 0;
    Name = nullptr;
    Description = nullptr;
    Callback = nullptr;
    return this;
}

// Helpers local to this file.
namespace
{
// Shared contiguous property schemas; lazy initialization publishes the guard first.
char s_EmptyPropertyMetadata[4] = {};
ShadingPropertyRecord s_AtmospherePropertySchema[9] = {};
bool s_AtmospherePropertySchemaInitialized = false;

// Single-pass and detail families share their respective contiguous property tables.
ShadingPropertyRecord s_SinglePassPropertySchema[10] = {};
bool s_SinglePassPropertySchemaInitialized = false;
ShadingPropertyRecord s_IllumDetailPropertySchema[18] = {};
bool s_IllumDetailPropertySchemaInitialized = false;
ShadingPropertyRecord s_MaskedDetailPropertySchema[18] = {};
bool s_MaskedDetailPropertySchemaInitialized = false;
ShadingPropertyRecord s_BtDetailPropertySchema[13] = {};
bool s_BtDetailPropertySchemaInitialized = false;
ShadingPropertyRecord s_DetailMapPropertySchema[13] = {};
bool s_DetailMapPropertySchemaInitialized = false;
ShadingPropertyRecord s_Detail2PassPropertySchema[13] = {};
bool s_Detail2PassPropertySchemaInitialized = false;
ShadingPropertyRecord s_EcEtPropertySchema[5] = {};
bool s_EcEtPropertySchemaInitialized = false;
ShadingPropertyRecord s_DcDtEtPropertySchema[9] = {};
bool s_DcDtEtPropertySchemaInitialized = false;
ShadingPropertyRecord s_NebulaPropertySchema[4] = {};
bool s_NebulaPropertySchemaInitialized = false;
ShadingPropertyRecord s_LightMapPropertySchema[4] = {};
bool s_LightMapPropertySchemaInitialized = false;

void ConstructPropertyRecords(ShadingPropertyRecord* records, unsigned long count)
{
    for (unsigned long index = 0; index < count; ++index)
        records[index].Construct();
}

// All schema on-exit bodies clear the COM pointer before calling Release.
void ReleaseSchemaPayload(ShadingPropertyValue& value)
{
    if (value.Type == MATERIAL_PARAM_COMPONENT)
    {
        IDAComponent* component = reinterpret_cast<IDAComponent*>(value.Payload0);
        value.Payload0 = 0;
        if (component != nullptr)
            component->Release();
        value.Payload0 = 0;
    }
    else
        value.ReleaseOwnedPayload();
}

void DestroyPropertyRecords(ShadingPropertyRecord* records, unsigned long count)
{
    for (unsigned long remaining = count; remaining != 0; --remaining)
    {
        ShadingPropertyRecord& record = records[remaining - 1];
        record.Flags = 0;
        record.Name = nullptr;
        record.Description = nullptr;
        record.Callback = nullptr;
        ReleaseSchemaPayload(record.Maximum);
        ReleaseSchemaPayload(record.Minimum);
        ReleaseSchemaPayload(record.Current);
    }
}

void DestroyAtmospherePropertySchema()
{
    DestroyPropertyRecords(s_AtmospherePropertySchema, _countof(s_AtmospherePropertySchema));
}

void DestroySinglePassPropertySchema()
{
    DestroyPropertyRecords(s_SinglePassPropertySchema, _countof(s_SinglePassPropertySchema));
}

void DestroyIllumDetailPropertySchema()
{
    DestroyPropertyRecords(s_IllumDetailPropertySchema, _countof(s_IllumDetailPropertySchema));
}

void DestroyEcEtPropertySchema()
{
    DestroyPropertyRecords(s_EcEtPropertySchema, _countof(s_EcEtPropertySchema));
}

void DestroyDcDtEtPropertySchema()
{
    DestroyPropertyRecords(s_DcDtEtPropertySchema, _countof(s_DcDtEtPropertySchema));
}

void SetAtmospherePropertyRecord(ShadingPropertyRecord& record, unsigned long flags,
                                 const char* name, const char* description,
                                 unsigned long currentType, const void* current,
                                 unsigned long minimumType, const void* minimum,
                                 unsigned long maximumType, const void* maximum)
{
    record.Flags = flags;
    record.Name = name;
    record.Description = description;
    record.Callback = s_EmptyPropertyMetadata;
    record.Current.Assign(currentType, current);
    record.Minimum.Assign(minimumType, minimum);
    record.Maximum.Assign(maximumType, maximum);
}

void SetSinglePassPropertyRecord(ShadingPropertyRecord& record, unsigned long flags,
                                 const char* name, const char* description,
                                 unsigned long currentType, const void* current,
                                 unsigned long minimumType, const void* minimum,
                                 unsigned long maximumType, const void* maximum)
{
    record.Flags = flags;
    record.Name = name;
    record.Description = description;
    // The address of the metadata block is stored, not its contents.
    record.Callback = s_EmptyPropertyMetadata;
    record.Current.Assign(currentType, current);
    record.Minimum.Assign(minimumType, minimum);
    record.Maximum.Assign(maximumType, maximum);
}

void InitializeAtmospherePropertySchema()
{
    if (!s_AtmospherePropertySchemaInitialized)
    {
        s_AtmospherePropertySchemaInitialized = true;
        ConstructPropertyRecords(s_AtmospherePropertySchema, _countof(s_AtmospherePropertySchema));
        std::atexit(DestroyAtmospherePropertySchema);
    }
    if (s_AtmospherePropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;

    static const float AMBIENT_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float AMBIENT_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float AMBIENT_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_AMBIENT], 0x0, "Ac", "Ambient Color",
                                MATERIAL_PARAM_VECTOR3, AMBIENT_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, AMBIENT_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, AMBIENT_MAXIMUM);
    static const float DIFFUSE_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float DIFFUSE_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float DIFFUSE_MAXIMUM[] = {10.0f, 10.0f, 10.0f};
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MAXIMUM);
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_FADE_TEXTURE_NAME], 0x0, "Dt_name", "Fade 1D Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_FADE_TEXTURE_WRAP], 0x0, "Dt_flags", "Fade 1D Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_FADE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Fade 1D Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, (const void*)ADDRESS_MODE_CLAMP,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_FADE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Fade 1D Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, (const void*)ADDRESS_MODE_CLAMP,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    static const float FADE_OFF_DEFAULT[] = {1.0f};
    static const float FADE_OFF_MINIMUM[] = {-FLT_MAX};
    static const float FADE_OFF_MAXIMUM[] = {FLT_MAX};
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_FADE_OFF], 0x0, "Fade", "Fade Off",
                                MATERIAL_PARAM_FLOAT, FADE_OFF_DEFAULT,
                                MATERIAL_PARAM_FLOAT, FADE_OFF_MINIMUM,
                                MATERIAL_PARAM_FLOAT, FADE_OFF_MAXIMUM);
    static const float ALPHA_DEFAULT[] = {0.75f};
    static const float ALPHA_MINIMUM[] = {-FLT_MAX};
    static const float ALPHA_MAXIMUM[] = {FLT_MAX};
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_ALPHA], 0x0, "Alpha", "Alpha",
                                MATERIAL_PARAM_FLOAT, ALPHA_DEFAULT,
                                MATERIAL_PARAM_FLOAT, ALPHA_MINIMUM,
                                MATERIAL_PARAM_FLOAT, ALPHA_MAXIMUM);
    static const float SCALE_DEFAULT[] = {1.025f};
    static const float SCALE_MINIMUM[] = {-FLT_MAX};
    static const float SCALE_MAXIMUM[] = {FLT_MAX};
    SetAtmospherePropertyRecord(s_AtmospherePropertySchema[ATMOSPHERE_SCALE], 0x0, "Scale", "Scale",
                                MATERIAL_PARAM_FLOAT, SCALE_DEFAULT,
                                MATERIAL_PARAM_FLOAT, SCALE_MINIMUM,
                                MATERIAL_PARAM_FLOAT, SCALE_MAXIMUM);
}

void InitializeSinglePassPropertySchema()
{
    if (!s_SinglePassPropertySchemaInitialized)
    {
        s_SinglePassPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_SinglePassPropertySchema, _countof(s_SinglePassPropertySchema));
        std::atexit(DestroySinglePassPropertySchema);
    }
    if (s_SinglePassPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;

    static const float AMBIENT_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float AMBIENT_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float AMBIENT_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_AMBIENT], 0x0, "Ac", "Ambient Color",
                                MATERIAL_PARAM_VECTOR3, AMBIENT_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, AMBIENT_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, AMBIENT_MAXIMUM);
    static const float DIFFUSE_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float DIFFUSE_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float DIFFUSE_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MAXIMUM);
    static const float EMISSIVE_DEFAULT[] = {0.0f, 0.0f, 0.0f};
    static const float EMISSIVE_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float EMISSIVE_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_EMISSIVE], 0x0, "Ec", "Emissive Color",
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_MAXIMUM);
    static const float SPECULAR_DEFAULT[] = {0.0f, 0.0f, 0.0f};
    static const float SPECULAR_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float SPECULAR_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_SPECULAR], 0x0, "Sc", "Specular Color",
                                MATERIAL_PARAM_VECTOR3, SPECULAR_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, SPECULAR_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, SPECULAR_MAXIMUM);
    static const float SPECULAR_POWER_DEFAULT[] = {0.0f};
    static const float SPECULAR_POWER_MINIMUM[] = {0.0f};
    static const float SPECULAR_POWER_MAXIMUM[] = {1.0f};
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_SPECULAR_POWER], 0x0, "Sp", "Specular Power",
                                MATERIAL_PARAM_FLOAT, SPECULAR_POWER_DEFAULT,
                                MATERIAL_PARAM_FLOAT, SPECULAR_POWER_MINIMUM,
                                MATERIAL_PARAM_FLOAT, SPECULAR_POWER_MAXIMUM);
    static const float OPACITY_DEFAULT[] = {1.0f};
    static const float OPACITY_MINIMUM[] = {0.0f};
    static const float OPACITY_MAXIMUM[] = {1.0f};
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_OPACITY], 0x0, "Oc", "Opacity ",
                                MATERIAL_PARAM_FLOAT, OPACITY_DEFAULT,
                                MATERIAL_PARAM_FLOAT, OPACITY_MINIMUM,
                                MATERIAL_PARAM_FLOAT, OPACITY_MAXIMUM);
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_TEXTURE_NAME], 0x0, "Dt_name", "Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_TEXTURE_WRAP], 0x0, "Dt_flags", "Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_SinglePassPropertySchema[SINGLE_PASS_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
}

void InitializeDetailPropertyRecords(ShadingPropertyRecord* records)
{
    static const float ZERO3[3] = {0.0f, 0.0f, 0.0f};
    static const float WHITE3[3] = {1.0f, 1.0f, 1.0f};

    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_AMBIENT], 0, "Ac", "Ambient Color", MATERIAL_PARAM_VECTOR3,
                                WHITE3, MATERIAL_PARAM_VECTOR3, ZERO3, MATERIAL_PARAM_VECTOR3, WHITE3);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE], 0, "Dc", "Diffuse Color", MATERIAL_PARAM_VECTOR3,
                                WHITE3, MATERIAL_PARAM_VECTOR3, ZERO3, MATERIAL_PARAM_VECTOR3, WHITE3);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE_TEXTURE_NAME], 0, "Dt_name",
                                "Diffuse Texture Name", MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME, MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE_TEXTURE_WRAP], 0, "Dt_flags",
                                "Diffuse Texture Wrap Mode", MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags",
                                "Diffuse Texture U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, (const void*)ADDRESS_MODE_CLAMP, MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags",
                                "Diffuse Texture V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, (const void*)ADDRESS_MODE_CLAMP, MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_FLIP_U], 0, "flip u", "Flip U ", MATERIAL_PARAM_INTEGER,
                                nullptr, MATERIAL_PARAM_INTEGER, nullptr, MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_FLIP_V], 0, "flip v", "Flip V ", MATERIAL_PARAM_INTEGER,
                                nullptr, MATERIAL_PARAM_INTEGER, nullptr, MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA0_TEXTURE_NAME], 0, "Dm0_name",
                                "Detail Texture Alpha0 Name", MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME, MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME,
                                nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA0_TEXTURE_WRAP], 0, "Dm0_flags",
                                "Detail Texture Alpha0 Wrap Mode", MATERIAL_PARAM_WRAP_MODE,
                                (const void*)WRAP_MODE_COORD_SET_0, MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dm0_flags",
                                "Detail Texture Alpha0 U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dm0_flags",
                                "Detail Texture Alpha0 V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_TILE_RATE0], 0, "TileRate0",
                                "Tile Rate Alpha0", MATERIAL_PARAM_FLOAT, &DEFAULT_TILE_RATE, MATERIAL_PARAM_FLOAT, &FLOAT_LOWEST, MATERIAL_PARAM_FLOAT,
                                &FLOAT_HIGHEST);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA1_TEXTURE_NAME], 0, "Dm1_name",
                                "Detail Texture Alpha1 Name", MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME, MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME,
                                nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA1_TEXTURE_WRAP], 0, "Dm1_flags",
                                "Detail Texture Alpha1 Wrap Mode", MATERIAL_PARAM_WRAP_MODE,
                                (const void*)WRAP_MODE_COORD_SET_0, MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dm1_flags",
                                "Detail Texture Alpha1 U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dm1_flags",
                                "Detail Texture Alpha1 V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[TWO_DETAIL_MAP_TILE_RATE1], 0, "TileRate1",
                                "Tile Rate Alpha1", MATERIAL_PARAM_FLOAT, &DEFAULT_TILE_RATE, MATERIAL_PARAM_FLOAT, &FLOAT_LOWEST, MATERIAL_PARAM_FLOAT,
                                &FLOAT_HIGHEST);
}

void InitializeIllumDetailPropertySchema()
{
    if (!s_IllumDetailPropertySchemaInitialized)
    {
        s_IllumDetailPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_IllumDetailPropertySchema, _countof(s_IllumDetailPropertySchema));
        std::atexit(DestroyIllumDetailPropertySchema);
    }
    // The first row's type guards the defaults independently of construction.
    if (s_IllumDetailPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;
    InitializeDetailPropertyRecords(s_IllumDetailPropertySchema);
}

void DestroyMaskedDetailPropertySchema()
{
    DestroyPropertyRecords(s_MaskedDetailPropertySchema, _countof(s_MaskedDetailPropertySchema));
}

void InitializeMaskedDetailPropertySchema()
{
    if (!s_MaskedDetailPropertySchemaInitialized)
    {
        s_MaskedDetailPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_MaskedDetailPropertySchema, _countof(s_MaskedDetailPropertySchema));
        std::atexit(DestroyMaskedDetailPropertySchema);
    }
    // The first row's type guards the defaults independently of construction.
    if (s_MaskedDetailPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;
    InitializeDetailPropertyRecords(s_MaskedDetailPropertySchema);
}

void InitializeDetail2PassPropertyRecords(ShadingPropertyRecord* records)
{
    static const float ZERO3[3] = {0.0f, 0.0f, 0.0f};
    static const float WHITE3[3] = {1.0f, 1.0f, 1.0f};
    static const float TEN3[3] = {10.0f, 10.0f, 10.0f};

    SetSinglePassPropertyRecord(records[DETAIL_MAP_AMBIENT], 0, "Ac", "Ambient Color", MATERIAL_PARAM_VECTOR3,
                                WHITE3, MATERIAL_PARAM_VECTOR3, ZERO3, MATERIAL_PARAM_VECTOR3, WHITE3);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE], 0, "Dc", "Diffuse Color", MATERIAL_PARAM_VECTOR3,
                                WHITE3, MATERIAL_PARAM_VECTOR3, ZERO3, MATERIAL_PARAM_VECTOR3, TEN3);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE_TEXTURE_NAME], 0, "Dt_name",
                                "Diffuse Texture Name", MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME, MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE_TEXTURE_WRAP], 0, "Dt_flags",
                                "Diffuse Texture Wrap Mode", MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags",
                                "Diffuse Texture U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, (const void*)ADDRESS_MODE_CLAMP, MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags",
                                "Diffuse Texture V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, (const void*)ADDRESS_MODE_CLAMP, MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_FLIP_U], 0, "flip u", "Flip U ", MATERIAL_PARAM_INTEGER,
                                nullptr, MATERIAL_PARAM_INTEGER, nullptr, MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_FLIP_V], 0, "flip v", "Flip V ", MATERIAL_PARAM_INTEGER,
                                nullptr, MATERIAL_PARAM_INTEGER, nullptr, MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DETAIL_TEXTURE_NAME], 0, "Dm1_name",
                                "Detail Texture Name", MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME, MATERIAL_PARAM_TEXTURE_NAME, nullptr, MATERIAL_PARAM_TEXTURE_NAME,
                                nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DETAIL_TEXTURE_WRAP], 0, "Dm1_flags",
                                "Detail Texture Wrap Mode", MATERIAL_PARAM_WRAP_MODE,
                                (const void*)WRAP_MODE_COORD_SET_0, MATERIAL_PARAM_WRAP_MODE, nullptr, MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dm1_flags",
                                "Detail Texture U Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dm1_flags",
                                "Detail Texture V Address Mode", MATERIAL_PARAM_ADDRESS_MODE, nullptr, MATERIAL_PARAM_ADDRESS_MODE,
                                nullptr, MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[DETAIL_MAP_TILE_RATE], 0, "TileRate",
                                "Tile Rate ", MATERIAL_PARAM_FLOAT, &DEFAULT_TILE_RATE, MATERIAL_PARAM_FLOAT, &FLOAT_LOWEST, MATERIAL_PARAM_FLOAT,
                                &FLOAT_HIGHEST);
}

void DestroyDetail2PassPropertySchema()
{
    DestroyPropertyRecords(s_Detail2PassPropertySchema, _countof(s_Detail2PassPropertySchema));
}

void InitializeDetail2PassPropertySchema()
{
    if (!s_Detail2PassPropertySchemaInitialized)
    {
        s_Detail2PassPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_Detail2PassPropertySchema, _countof(s_Detail2PassPropertySchema));
        std::atexit(DestroyDetail2PassPropertySchema);
    }
    // The first row's type guards the defaults independently of construction.
    if (s_Detail2PassPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;
    InitializeDetail2PassPropertyRecords(s_Detail2PassPropertySchema);
}

// Retail: 0x06eb83e0
void DestroyDetailMapPropertySchema()
{
    DestroyPropertyRecords(s_DetailMapPropertySchema, _countof(s_DetailMapPropertySchema));
}

void InitializeDetailMapPropertySchema()
{
    if (!s_DetailMapPropertySchemaInitialized)
    {
        s_DetailMapPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_DetailMapPropertySchema, _countof(s_DetailMapPropertySchema));
        std::atexit(DestroyDetailMapPropertySchema);
    }
    if (s_DetailMapPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;

    static const float AMBIENT_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float AMBIENT_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float AMBIENT_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_AMBIENT], 0x0, "Ac", "Ambient Color",
                                MATERIAL_PARAM_VECTOR3, AMBIENT_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, AMBIENT_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, AMBIENT_MAXIMUM);
    static const float DIFFUSE_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float DIFFUSE_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float DIFFUSE_MAXIMUM[] = {10.0f, 10.0f, 10.0f};
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MAXIMUM);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE_TEXTURE_NAME], 0x0, "Dt_name", "Diffuse Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE_TEXTURE_WRAP], 0x0, "Dt_flags", "Diffuse Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Diffuse Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, (const void*)ADDRESS_MODE_CLAMP,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Diffuse Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, (const void*)ADDRESS_MODE_CLAMP,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_FLIP_U], 0x0, "flip u", "Flip U ",
                                MATERIAL_PARAM_INTEGER, nullptr,
                                MATERIAL_PARAM_INTEGER, nullptr,
                                MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_FLIP_V], 0x0, "flip v", "Flip V ",
                                MATERIAL_PARAM_INTEGER, nullptr,
                                MATERIAL_PARAM_INTEGER, nullptr,
                                MATERIAL_PARAM_INTEGER, (void*)1);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DETAIL_TEXTURE_NAME], 0x0, "Dm_name", "Detail Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DETAIL_TEXTURE_WRAP], 0x0, "Dm_flags", "Detail Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dm_flags", "Detail Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dm_flags", "Detail Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    static const float TILE_RATE_DEFAULT[] = {4.0f};
    static const float TILE_RATE_MINIMUM[] = {-FLT_MAX};
    static const float TILE_RATE_MAXIMUM[] = {FLT_MAX};
    SetSinglePassPropertyRecord(s_DetailMapPropertySchema[DETAIL_MAP_TILE_RATE], 0x0, "TileRate", "Tile Rate ",
                                MATERIAL_PARAM_FLOAT, TILE_RATE_DEFAULT,
                                MATERIAL_PARAM_FLOAT, TILE_RATE_MINIMUM,
                                MATERIAL_PARAM_FLOAT, TILE_RATE_MAXIMUM);
}

void DestroyBtDetailPropertySchema()
{
    DestroyPropertyRecords(s_BtDetailPropertySchema, _countof(s_BtDetailPropertySchema));
}

void InitializeBtDetailPropertySchema()
{
    if (!s_BtDetailPropertySchemaInitialized)
    {
        s_BtDetailPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_BtDetailPropertySchema, _countof(s_BtDetailPropertySchema));
        std::atexit(DestroyBtDetailPropertySchema);
    }
    if (s_BtDetailPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;

    static const float AMBIENT_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float AMBIENT_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float AMBIENT_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_AMBIENT], 0x0, "Ac", "Ambient Color",
                                MATERIAL_PARAM_VECTOR3, AMBIENT_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, AMBIENT_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, AMBIENT_MAXIMUM);
    static const float DIFFUSE_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float DIFFUSE_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float DIFFUSE_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MAXIMUM);
    static const float EMISSIVE_DEFAULT[] = {0.0f, 0.0f, 0.0f};
    static const float EMISSIVE_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float EMISSIVE_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_EMISSIVE], 0x0, "Ec", "Emissive Color",
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_MAXIMUM);
    static const float SPECULAR_DEFAULT[] = {0.0f, 0.0f, 0.0f};
    static const float SPECULAR_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float SPECULAR_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_SPECULAR], 0x0, "Sc", "Specular Color",
                                MATERIAL_PARAM_VECTOR3, SPECULAR_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, SPECULAR_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, SPECULAR_MAXIMUM);
    static const float SPECULAR_POWER_DEFAULT[] = {0.0f};
    static const float SPECULAR_POWER_MINIMUM[] = {0.0f};
    static const float SPECULAR_POWER_MAXIMUM[] = {1.0f};
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_SPECULAR_POWER], 0x0, "Sp", "Specular Power",
                                MATERIAL_PARAM_FLOAT, SPECULAR_POWER_DEFAULT,
                                MATERIAL_PARAM_FLOAT, SPECULAR_POWER_MINIMUM,
                                MATERIAL_PARAM_FLOAT, SPECULAR_POWER_MAXIMUM);
    static const float OPACITY_DEFAULT[] = {1.0f};
    static const float OPACITY_MINIMUM[] = {0.0f};
    static const float OPACITY_MAXIMUM[] = {1.0f};
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_OPACITY], 0x0, "Oc", "Opacity ",
                                MATERIAL_PARAM_FLOAT, OPACITY_DEFAULT,
                                MATERIAL_PARAM_FLOAT, OPACITY_MINIMUM,
                                MATERIAL_PARAM_FLOAT, OPACITY_MAXIMUM);
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_TEXTURE_NAME], 0x0, "Dt_name", "Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_TEXTURE_WRAP], 0x0, "Dt_flags", "Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_DETAIL_TEXTURE_NAME], 0x0, "Bt_name", "DetailTexture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_DETAIL_TEXTURE_WRAP], 0x0, "Bt_flags", "DetailTexture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(s_BtDetailPropertySchema[BT_DETAIL_DETAIL_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Bt_flags", "DetailTexture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);

}

// The one-texture records shared by the Nebula and light-map schemas.
void InitializeTexturePropertyRecords(ShadingPropertyRecord* records)
{
    SetSinglePassPropertyRecord(records[NEBULA_TEXTURE_NAME], 0, "Dt_name", "Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(records[NEBULA_TEXTURE_WRAP], 0, "Dt_flags", "Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(records[NEBULA_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(records[NEBULA_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
}

// Retail: 0x06ebc720
void DestroyNebulaPropertySchema()
{
    // Four records, each in Maximum, Minimum, Current order.
    DestroyPropertyRecords(s_NebulaPropertySchema, _countof(s_NebulaPropertySchema));
}

void InitializeNebulaPropertySchema()
{
    if (!s_NebulaPropertySchemaInitialized)
    {
        s_NebulaPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_NebulaPropertySchema, _countof(s_NebulaPropertySchema));
        std::atexit(DestroyNebulaPropertySchema);
    }
    if (s_NebulaPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;
    InitializeTexturePropertyRecords(s_NebulaPropertySchema);
}

// Retail: 0x06ebaab0
void DestroyLightMapPropertySchema()
{
    // The light map has its own four-record table and exit registration.
    DestroyPropertyRecords(s_LightMapPropertySchema, _countof(s_LightMapPropertySchema));
}

void InitializeLightMapPropertySchema()
{
    if (!s_LightMapPropertySchemaInitialized)
    {
        s_LightMapPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_LightMapPropertySchema, _countof(s_LightMapPropertySchema));
        std::atexit(DestroyLightMapPropertySchema);
    }
    if (s_LightMapPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;
    InitializeTexturePropertyRecords(s_LightMapPropertySchema);
}

void InitializeEcEtPropertySchema()
{
    if (!s_EcEtPropertySchemaInitialized)
    {
        s_EcEtPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_EcEtPropertySchema, _countof(s_EcEtPropertySchema));
        std::atexit(DestroyEcEtPropertySchema);
    }
    if (s_EcEtPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;

    static const float EMISSIVE_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float EMISSIVE_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float EMISSIVE_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_EcEtPropertySchema[EC_ET_EMISSIVE], 0x4, "Ec", "Emissive Color",
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, EMISSIVE_MAXIMUM);
    SetSinglePassPropertyRecord(s_EcEtPropertySchema[EC_ET_EMISSIVE_TEXTURE_NAME], 0x0, "Et_name", "Emissive Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(s_EcEtPropertySchema[EC_ET_EMISSIVE_TEXTURE_WRAP], 0x0, "Et_flags", "Emissive Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(s_EcEtPropertySchema[EC_ET_EMISSIVE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Et_flags", "Emissive Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_EcEtPropertySchema[EC_ET_EMISSIVE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Et_flags", "Emissive Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
}

void InitializeDcDtEtPropertySchema()
{
    if (!s_DcDtEtPropertySchemaInitialized)
    {
        s_DcDtEtPropertySchemaInitialized = true;
        ConstructPropertyRecords(s_DcDtEtPropertySchema, _countof(s_DcDtEtPropertySchema));
        std::atexit(DestroyDcDtEtPropertySchema);
    }
    if (s_DcDtEtPropertySchema[0].Current.Type != MATERIAL_PARAM_NONE)
        return;

    static const float DIFFUSE_DEFAULT[] = {1.0f, 1.0f, 1.0f};
    static const float DIFFUSE_MINIMUM[] = {0.0f, 0.0f, 0.0f};
    static const float DIFFUSE_MAXIMUM[] = {1.0f, 1.0f, 1.0f};
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE], 0x0, "Dc", "Diffuse Color",
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_DEFAULT,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MINIMUM,
                                MATERIAL_PARAM_VECTOR3, DIFFUSE_MAXIMUM);
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE_TEXTURE_NAME], 0x0, "Dt_name", "Diffuse Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE_TEXTURE_WRAP], 0x0, "Dt_flags", "Diffuse Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Diffuse Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Diffuse Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_EMISSIVE_TEXTURE_NAME], 0x0, "Et_name", "Emissive Texture Name",
                                MATERIAL_PARAM_TEXTURE_NAME, NO_TEXTURE_NAME,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr,
                                MATERIAL_PARAM_TEXTURE_NAME, nullptr);
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_EMISSIVE_TEXTURE_WRAP], 0x0, "Et_flags", "Emissive Texture Wrap Mode",
                                MATERIAL_PARAM_WRAP_MODE, (const void*)WRAP_MODE_COORD_SET_0,
                                MATERIAL_PARAM_WRAP_MODE, nullptr,
                                MATERIAL_PARAM_WRAP_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_U], MATERIAL_PARAM_FLAG_ADDRESS_U, "Et_flags", "Emissive Texture U Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
    SetSinglePassPropertyRecord(s_DcDtEtPropertySchema[DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_V], MATERIAL_PARAM_FLAG_ADDRESS_V, "Et_flags", "Emissive Texture V Address Mode",
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr,
                                MATERIAL_PARAM_ADDRESS_MODE, nullptr);
}
} // namespace

ShadingPropertyRecord* GetAtmospherePropertySchema()
{
    InitializeAtmospherePropertySchema();
    return s_AtmospherePropertySchema;
}

ShadingPropertyRecord* GetSinglePassPropertySchema()
{
    InitializeSinglePassPropertySchema();
    return s_SinglePassPropertySchema;
}

ShadingPropertyRecord* GetEcEtPropertySchema()
{
    InitializeEcEtPropertySchema();
    return s_EcEtPropertySchema;
}

ShadingPropertyRecord* GetDcDtEtPropertySchema()
{
    InitializeDcDtEtPropertySchema();
    return s_DcDtEtPropertySchema;
}

CMaterialInner::CMaterialInner(CMaterial* owner) : m_RefCount(1), m_Owner(owner) {}

// Answers IMaterial only.
// Retail: 0x06ebe3a0
Genresult DACOM_API CMaterialInner::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, IID_IMaterial) == 0)
    {
        m_Owner->AddRef();
        *out = static_cast<IMaterial*>(m_Owner);
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CMaterialInner::AddRef()
{
    return ++m_RefCount;
}

// Retail: 0x06eb65f0
unsigned long DACOM_API CMaterialInner::Release()
{
    // The inner count never delegates to the aggregate outer.
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        delete m_Owner;
    }
    return remaining;
}

CMaterial::CMaterial()
    : m_Pipeline(nullptr),
      m_TexLib(nullptr),
      m_VBMgr(nullptr),
      m_RPDraw(nullptr),
      m_InstanceName(nullptr),
      m_TexBlocks(nullptr),
      m_TexCount(0),
      // Diffuse and ambient white and opaque; specular, emissive and power zero.
      m_Material{{1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {}, {}, 0.0f},
      m_AlphaBlend(0),
      m_AlphaTest(0)
{
}

CSinglePassMaterial::CSinglePassMaterial() : m_MatAnim(nullptr) {}

// Retail: 0x06ebe490
CSinglePassMaterial::~CSinglePassMaterial() noexcept(false)
{
    // The held animation is released before any texture group.
    if (m_MatAnim != nullptr)
    {
        m_MatAnim->Release();
        m_MatAnim = nullptr;
    }
}

CDcDtEtMaterial::CDcDtEtMaterial() : m_SecondaryTextureEnabled(true) {}

CAtmosphereMaterial::CAtmosphereMaterial() : m_FadeOff(1.0f), m_Alpha(0.75f), m_AtmosphereReady(0)
{
    m_Scale = 1.025f;
}

CBtDetailMapMaterial::CBtDetailMapMaterial()
    : m_SecondaryTextureEnabled(true), m_SecondaryTextureVerified(true)
{
}

CDetailMap2PassMaterial::CDetailMap2PassMaterial()
    : m_DetailFlipU(0),
      m_DetailFlipV(0),
      m_DetailTileRate0(4.0f),
      m_DetailPassCount(2),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

CDetailMapMaterial::CDetailMapMaterial()
    : m_DetailFlipU(0),
      m_DetailFlipV(0),
      m_DetailTileRate0(4.0f),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

CTwoDetailMapMaterial::CTwoDetailMapMaterial()
    : m_DetailFlipU(0),
      m_DetailFlipV(0),
      m_DetailTileRate0(4.0f),
      m_DetailTileRate1(4.0f),
      m_DetailPassCount(2),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

// Retail: 0x06ebc150
CMaterial::~CMaterial() noexcept(false)
{
    // The forward group release uses the live count.
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        if (m_TexBlocks[index].TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(m_TexBlocks[index].TextureID);
            m_TexBlocks[index].TextureID = NO_TEXTURE_PLAYBACK;
        }
    }
    // The vector delete destroys the names in reverse over the allocation's count, not m_TexCount.
    delete[] m_TexBlocks;
    m_TexBlocks = nullptr;
    m_TexLib = nullptr;
    m_Pipeline = nullptr;
    m_VBMgr = nullptr;
    delete[] m_InstanceName;
    m_InstanceName = nullptr;
}

// Helpers local to this file.
namespace
{
    CI3DMathEngine* s_MathEngine = nullptr;

    // Replaces a camera distance or shell thickness that is not above zero.
    const float ATMOSPHERE_EPSILON = 1e-7f;
} // namespace

// Retail: 0x06eb1200
Genresult DACOM_API CMaterial::Initialize(IDAComponent* component)
{
    // The interfaces are borrowed: each is released right after its query.
    if (component == nullptr)
        return GR_GENERIC;
    if (component->QueryInterface(IID_ITextureLibraryA, (void**)&m_TexLib) < 0)
        return GR_GENERIC;
    m_TexLib->Release();
    if (component->QueryInterface(IID_IRenderPipeline8B, (void**)(&m_Pipeline)) < 0)
        return GR_GENERIC;
    m_Pipeline->Release();
    if (component->QueryInterface(IID_IRPDraw, (void**)&m_RPDraw) < 0)
        return GR_GENERIC;
    m_RPDraw->Release();
    if (component->QueryInterface(IID_IVertexBufferManager, (void**)&m_VBMgr) < 0)
        return GR_GENERIC;
    m_VBMgr->Release();

    return InitializeOwnedSchema();
}

// Allocate one texture block per name before storing the schema defaults.
Genresult CMaterial::InitializeOwnedSchema()
{
    void* table;
    const unsigned long count = GetParameterTable(&table);
    ShadingPropertyRecord* records = static_cast<ShadingPropertyRecord*>(table);
    m_TexCount = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        if (records[index].Current.Type == MATERIAL_PARAM_TEXTURE_NAME)
            ++m_TexCount;
    }
    if (m_TexCount != 0)
    {
        m_TexBlocks = new (std::nothrow) TexBlock[m_TexCount];
        if (m_TexBlocks != nullptr)
        {
            for (unsigned long index = 0; index < m_TexCount; ++index)
            {
                m_TexBlocks[index].Name = nullptr;
                m_TexBlocks[index].TextureID = NO_TEXTURE_PLAYBACK;
                m_TexBlocks[index].Frame.Handle = 0;
                m_TexBlocks[index].Flags = WRAP_MODE_COORD_SET_0;
                m_TexBlocks[index].AddressU = 0;
                m_TexBlocks[index].AddressV = 0;
                m_TexBlocks[index].SkipResolve = 0;
            }
        }
    }
    for (unsigned long index = 0; index < count; ++index)
        StoreParameterValue(index, &records[index], &records[index].Current);
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // Reads one word or float; the output is written only when the whole read succeeds.
    // Retail: 0x06eb3450
    Genresult ReadSinglePassWord(IFileSystem* fileSystem, const char* name, unsigned long* output,
                                 bool floatFlag = false)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return GR_GENERIC;
        unsigned long readValue;
        unsigned long bytesRead;
        const int readResult = fileSystem->Read(handle, &readValue, sizeof(readValue), &bytesRead, 0);
        const bool success = readResult != 0 && bytesRead == sizeof(readValue);
        if (success)
        {
            // The float case copies the word as a float.
            if (floatFlag)
                *reinterpret_cast<float*>(output) = *reinterpret_cast<const float*>(&readValue);
            else
                *output = readValue;
        }
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // Vector reads write directly; optional count is in float elements.
    // Retail: 0x06eb35d0
    Genresult ReadSinglePassVector(IFileSystem* fileSystem, const char* name,
                                   unsigned long count, void* out, unsigned long* outCount)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return GR_GENERIC;
        if (outCount != nullptr)
        {
            const unsigned long available = fileSystem->GetSize(handle, 0) / sizeof(float);
            if (available < count)
                count = available;
            *outCount = count;
        }
        const unsigned long size = count * sizeof(float);
        unsigned long bytesRead;
        const int readResult = fileSystem->Read(handle, out, size, &bytesRead, 0);
        const bool success = readResult != 0 && bytesRead == size;
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // Hands out the allocation before the read, also when the read fails.
    // Retail: 0x06eb36b0
    Genresult ReadSinglePassString(IFileSystem* fileSystem, const char* name,
                                   unsigned long size, char** out)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return GR_GENERIC;
        if (size == 0)
            size = fileSystem->GetSize(handle, 0);
        char* storage = new (std::nothrow) char[size];
        bool success = false;
        if (storage != nullptr)
        {
            *out = storage;
            unsigned long bytesRead;
            const int readResult = fileSystem->Read(handle, storage, size, &bytesRead, 0);
            success = readResult != 0 && bytesRead == size;
        }
        fileSystem->CloseFile(handle);
        return success ? GR_OK : GR_GENERIC;
    }
} // namespace

// Walks the actual schema in order; no aliases and no early texture resolve.
// Retail: 0x06eb1370
Genresult CMaterial::LoadDeclaredSchema(IFileSystem* fileSystem)
{
    void* table;
    const unsigned long count = GetParameterTable(&table);
    ShadingPropertyRecord* records = static_cast<ShadingPropertyRecord*>(table);
    for (unsigned long index = 0; index < count; ++index)
    {
        ShadingPropertyRecord& record = records[index];
        if ((record.Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        ShadingPropertyValue value = {};
        value.Type = record.Current.Type;
        Genresult result = GR_OK;
        switch (value.Type)
        {
        case MATERIAL_PARAM_INTEGER:
            result = ReadSinglePassWord(fileSystem, record.Name, &value.Payload0);
            break;
        case MATERIAL_PARAM_FLOAT:
            result = ReadSinglePassWord(fileSystem, record.Name, &value.Payload0, true);
            break;
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            result = ReadSinglePassVector(fileSystem, record.Name, value.Type == MATERIAL_PARAM_VECTOR3 ? 3 : 4,
                                          &value.Payload0, nullptr);
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            char* rawString;
            result = ReadSinglePassString(fileSystem, record.Name, 0, &rawString);
            if (result >= 0)
            {
                value.Assign(value.Type, rawString);
                delete[] rawString;
            }
            // A failed read does not move rawString into value.
            break;
        }
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            unsigned long packed;
            result = ReadSinglePassWord(fileSystem, record.Name, &packed);
            if (result < 0)
                break;

            if (value.Type == MATERIAL_PARAM_WRAP_MODE)
                value.Payload0 = (packed >> DT_FLAGS_WRAP_SHIFT) & DT_FLAGS_WRAP_FIELD;
            else
            {
                const bool v = (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 &&
                                (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0;
                value.Payload0 = (packed >> (v ? DT_FLAGS_ADDRESS_V_SHIFT : DT_FLAGS_ADDRESS_U_SHIFT)) &
                                 DT_FLAGS_ADDRESS_FIELD;
            }
            break;
        }
        default:
            // Type 6 and unknown types go to the property store unchanged.
            break;
        }
        if (result >= 0)
            StoreParameterValue(index, &record, &value);
        value.ReleaseOwnedPayload();
    }
    return GR_OK;
}

Genresult DACOM_API CMaterial::LoadFromFileSystem(IFileSystem* fileSystem)
{
    // Every material walks its actual table, including the null material's empty one.
    return LoadDeclaredSchema(fileSystem);
}

// Helpers local to this file.
namespace
{
    // Writes one property file; serves the word, float-element and byte writers alike.
    // Retail: 0x06eb3900
    Genresult WriteMaterialPropertyBytes(IFileSystem* fileSystem, const char* name,
                                         const void* buffer, unsigned long size)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        desc.Implementation = "UTF";
        desc.Access = GENERIC_READ | GENERIC_WRITE;
        desc.Creation = CREATE_ALWAYS;
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return E_FAIL;
        unsigned long bytesWritten;
        const int writeResult = fileSystem->Write(
            (unsigned long)handle, buffer, size, &bytesWritten, nullptr);
        const bool success = writeResult != 0 && bytesWritten == size;
        fileSystem->CloseFile(handle);
        return success ? GR_OK : E_FAIL;
    }
} // namespace

// Keep writing after failures. Wrap and both address modes share a word.
// Retail: 0x06eb1720
Genresult DACOM_API CMaterial::SaveProperties(IFileSystem* fileSystem)
{
    void* table;
    const unsigned long count = GetParameterTable(&table);
    ShadingPropertyRecord* records = static_cast<ShadingPropertyRecord*>(table);
    IFileSystem* files = fileSystem;
    Genresult result = GR_OK;
    for (unsigned long index = 0; index < count; ++index)
    {
        ShadingPropertyRecord& record = records[index];
        if ((record.Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) != 0)
            continue;
        ShadingPropertyValue value = {};
        value.Type = record.Current.Type;
        const unsigned long* target = (const unsigned long*)(GetParameterAddress(index));
        if (target == nullptr)
        {
            value.ReleaseOwnedPayload();
            result = GR_GENERIC;
            continue;
        }
        switch (value.Type)
        {
        case MATERIAL_PARAM_VECTOR4:
            value.Payload3 = target[3];
            [[fallthrough]];
        case MATERIAL_PARAM_VECTOR3:
            value.Payload2 = target[2];
            value.Payload1 = target[1];
            [[fallthrough]];
        default:
            value.Payload0 = target[0];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        case MATERIAL_PARAM_COMPONENT:
            value.Assign(value.Type, (const void*)(target[0]));
            break;
        }
        Genresult writeResult = GR_OK;
        switch (value.Type)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
            writeResult = WriteMaterialPropertyBytes(files, record.Name, &value.Payload0, sizeof(value.Payload0));
            break;
        case MATERIAL_PARAM_VECTOR3:
        case MATERIAL_PARAM_VECTOR4:
            writeResult = WriteMaterialPropertyBytes(files, record.Name, &value.Payload0,
                                                     value.Type == MATERIAL_PARAM_VECTOR3 ? 3 * sizeof(float) : 4 * sizeof(float));
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            const char* text = (const char*)(value.Payload0);
            writeResult = WriteMaterialPropertyBytes(files, record.Name, text,
                (unsigned long)(std::strlen(text) + 1));
            break;
        }
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        {
            unsigned long packed = 0;
            ReadSinglePassWord(files, record.Name, &packed); // Read failure is ignored.
            if (value.Type == MATERIAL_PARAM_WRAP_MODE)
                packed = (packed & ~DT_FLAGS_WRAP_MASK) | ((value.Payload0 << DT_FLAGS_WRAP_SHIFT) & DT_FLAGS_WRAP_MASK);
            else
            {
                const bool v = (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 &&
                                (record.Flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0;
                if (!v)
                    packed = (packed & ~DT_FLAGS_ADDRESS_U_MASK) | (value.Payload0 & DT_FLAGS_ADDRESS_U_MASK);
                // U also writes the V bits.
                packed = (packed & ~DT_FLAGS_ADDRESS_V_MASK) |
                         ((value.Payload0 << DT_FLAGS_ADDRESS_V_SHIFT) & DT_FLAGS_ADDRESS_V_MASK);
            }
            writeResult = WriteMaterialPropertyBytes(files, record.Name, &packed, sizeof(packed));
            break;
        }
        default:
            // Component values, types 0 and 10 and unknown types are copied and cleaned up
            // but not written.
            break;
        }
        if (writeResult < 0)
            result = GR_GENERIC;
        value.ReleaseOwnedPayload();
    }
    return result;
}

// The animation library stays held across the whole verification.
// Retail: 0x06ebd810
Genresult DACOM_API CSinglePassMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    IMatAnimLibrary* animationLibrary = nullptr;
    const Genresult queryResult = m_Pipeline->QueryInterface(IID_IMatAnimLibrary, (void**)&animationLibrary);
    if (queryResult >= 0)
    {
        NameKey query;
        query.Name = m_InstanceName;
        query.CRC = DACOM_CRC::GetCRC32(m_InstanceName);
        if (m_MatAnim != nullptr)
        {
            m_MatAnim->Release();
            m_MatAnim = nullptr;
        }
        animationLibrary->CreateAnimationInstance(-1, &query, &m_MatAnim);
    }
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    if (animationLibrary != nullptr)
        animationLibrary->Release();
    return result;
}


// Test both passes even when global record 0 forces the single-pass fallback.
// Retail: 0x06eb6ef0
Genresult DACOM_API CDetailMap2PassMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    ApplyDetailPassState(0);
    const bool firstVerified = m_Pipeline->VerifyState() >= 0;
    ApplyDetailPassState(1);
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
        ApplyDetailPassState(0);
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Test both passes even when global record 0 forces the single-pass fallback.
// Retail: 0x06ebb680
Genresult DACOM_API CMasked2DetailMapMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    ApplyMaskedDetailPassState(0);
    const bool firstVerified = m_Pipeline->VerifyState() >= 0;
    ApplyMaskedDetailPassState(1);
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
        ApplyMaskedDetailPassState(0);
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Returns zero for an accepted pass setup, not the verify result.
// Retail: 0x06eb9920
Genresult DACOM_API CIllumDetailMapMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    bool firstVerified = false;
    bool secondVerified = false;
    m_DetailSecondStageVerified = true;
    if (m_DetailMultiPassEnabled)
    {
        ApplyIllumDetailPassState(0);
        firstVerified = m_Pipeline->VerifyState() >= 0;
        ApplyIllumDetailPassState(1);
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
            m_DetailPassCount = 1;
            m_DetailSecondStageVerified = false;
            m_DetailMultiPassEnabled = false;
            ApplyIllumDetailPassState(0);
            result = m_Pipeline->VerifyState();
        }
    }
    Teardown(nullptr);
    return result;
}

// Retail: 0x06ebcf70
Genresult DACOM_API CNullMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    return GR_OK;
}

// Global record 0 enables the secondary texture.
// Retail: 0x06eb52b0
Genresult DACOM_API CBtDetailMapMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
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
        // Rebinds before clearing both readiness flags.
        Bind(nullptr);
        m_SecondaryTextureVerified = false;
        m_SecondaryTextureEnabled = false;
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Global record 2 enables the secondary texture.
// Retail: 0x06eb63b0
Genresult DACOM_API CDcDtEtMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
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

// On fallback, bind again before clearing the second-stage flags.
// Retail: 0x06eb80d0
Genresult DACOM_API CDetailMapMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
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

// Force the atmosphere on for Bind only, then restore its previous state.
// Retail: 0x06eb2cb0
Genresult DACOM_API CAtmosphereMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    Setup();
    const unsigned char savedReady = m_AtmosphereReady;
    m_AtmosphereReady = 1;
    Bind(nullptr);
    m_AtmosphereReady = savedReady;
    const Genresult result = m_Pipeline->VerifyState();
    if (result != GR_OK)
    {
        char message[0x2000];
        std::sprintf(message, "failed to verify %s", m_InstanceName);
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
            __FILE__, __LINE__, message);
    }
    Teardown(nullptr);
    return result;
}

// The plain shared sequence: setup, bind, verify, teardown.
// Retail: 0x06eb3aa0
Genresult DACOM_API CMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
{
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    return result;
}

// Unsigned count; the blocks and the texture library must exist for the lookup.
// Retail: 0x06eb2c40
Genresult DACOM_API CAtmosphereMaterial::ResolveTextures(float /*delta*/)
{
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock& entry = m_TexBlocks[index];
        if (entry.TextureID == NO_TEXTURE_PLAYBACK)
            entry.Frame.Handle = 0;
        else if (entry.SkipResolve == 0)
            m_TexLib->GetFrame(entry.TextureID, TEXTURE_FRAME_CURRENT, &entry.Frame);
    }
    // The readiness comes from global record 1's value, not its active flag.
    m_AtmosphereReady = GetMaterialGlobalRecordValue(MATERIAL_RECORD_ATMOSPHERE) >= 1 ? 1 : 0;
    return GR_OK;
}

// Fetches the current frame handle of every texture block.
// Retail: 0x06eb3ae0
Genresult DACOM_API CMaterial::ResolveTextures(float /*delta*/)
{
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock* entry = &m_TexBlocks[index];
        if (entry->TextureID == NO_TEXTURE_PLAYBACK)
        {
            entry->Frame.Handle = 0;
            continue;
        }
        if (entry->SkipResolve != 0)
            continue;
        m_TexLib->GetFrame(entry->TextureID, TEXTURE_FRAME_CURRENT, &entry->Frame);
    }
    return GR_OK;
}

// The shared walk, then the secondary-texture gate from global record 2.
// Retail: 0x06eb6170
Genresult DACOM_API CDcDtEtMaterial::ResolveTextures(float delta)
{
    CMaterial::ResolveTextures(delta);
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_EMISSIVE_TEXTURES) >= 1;
    return GR_OK;
}

// An active animation transforms the first texture's UVs after its stage is bound.
// Retail: 0x06ebd8b0
Genresult DACOM_API CSinglePassMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, SINGLE_PASS_TSS_DIFFUSE, true, 0);
    ApplyDetailTable(m_Pipeline, SINGLE_PASS_TSS_DISABLE, true, 1);
    ApplyDetailTable(m_Pipeline, m_AlphaBlend != 0 ? SINGLE_PASS_RS_BLEND :
                     SINGLE_PASS_RS_OPAQUE, false, 0);
    if (m_MatAnim == nullptr)
        return GR_OK;

    float matrix[UV_MATRIX_ELEMENTS];
    IImaInstance* instance = m_MatAnim;
    if (instance->FillUVMatrix(matrix) != 0)
    {
        m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        m_Pipeline->SetTextureStageTransform(0, matrix);
    }
    return GR_OK;
}

// The light map multiplies the destination colour and overrides any vertex colours.
// Retail: 0x06eba720
Genresult DACOM_API CFLightMapMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    ApplyDetailTable(m_Pipeline, LIGHT_MAP_RS_NO_VERTEX_COLOR, false, 0);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, LIGHT_MAP_TSS_TEXTURE, true, 0);
    ApplyDetailTable(m_Pipeline, LIGHT_MAP_TSS_DISABLE, true, 1);
    ApplyDetailTable(m_Pipeline, LIGHT_MAP_RS_MULTIPLY, false, 0);
    return GR_OK;
}

// The material first, then the COLORVERTEX write for meshes with vertex colours.
// Retail: 0x06ebc600
Genresult DACOM_API CNebulaMaterial::Bind(MaterialSubmitContext* context)
{
    m_Pipeline->SetMaterial(&m_Material);
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->SourceVertices;
        if (source != nullptr && source->Diffuse.Base != nullptr)
            PipeSetRs(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    }
    TexBlock* block = &m_TexBlocks[0];
    PipeSetTexture(m_Pipeline, 0, block->Frame.Handle);
    PipeSetTss(m_Pipeline, 0, D3DTSS_TEXCOORDINDEX,
               block->Flags < WRAP_MODE_COORD_SET_0 ? 0 : block->Flags - WRAP_MODE_COORD_SET_0);
    PipeSetTss(m_Pipeline, 0, D3DTSS_ADDRESSU, block->AddressU + D3DTADDRESS_WRAP);
    PipeSetTss(m_Pipeline, 0, D3DTSS_ADDRESSV, block->AddressV + D3DTADDRESS_WRAP);
    ApplyStateTable(m_Pipeline, ATMOSPHERE_NEBULA_TSS0, true, 0);
    ApplyStateTable(m_Pipeline, ATMOSPHERE_NEBULA_TSS1, true, 1);
    ApplyStateTable(m_Pipeline, NEBULA_RS, false, 0);
    return GR_OK;
}

// Verification can force this bind even when global record 1 disables the atmosphere.
// Retail: 0x06eb2b40
Genresult DACOM_API CAtmosphereMaterial::Bind(MaterialSubmitContext* /*context*/)
{
    if (m_AtmosphereReady == 0)
        return GR_OK;
    m_Pipeline->SetMaterial(&m_Material);
    TexBlock* block = &m_TexBlocks[0];
    PipeSetTexture(m_Pipeline, 0, block->Frame.Handle);
    PipeSetTss(m_Pipeline, 0, D3DTSS_TEXCOORDINDEX,
               block->Flags < WRAP_MODE_COORD_SET_0 ? 0 : block->Flags - WRAP_MODE_COORD_SET_0);
    PipeSetTss(m_Pipeline, 0, D3DTSS_ADDRESSU, block->AddressU + D3DTADDRESS_WRAP);
    PipeSetTss(m_Pipeline, 0, D3DTSS_ADDRESSV, block->AddressV + D3DTADDRESS_WRAP);
    ApplyStateTable(m_Pipeline, ATMOSPHERE_NEBULA_TSS0, true, 0);
    ApplyStateTable(m_Pipeline, ATMOSPHERE_NEBULA_TSS1, true, 1);
    ApplyStateTable(m_Pipeline, ATMOSPHERE_RS, false, 0);
    return GR_OK;
}

// The enabled flag and the second block's id control stage 1.
// Retail: 0x06eb61e0
Genresult DACOM_API CDcDtEtMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    ApplyDetailTable(m_Pipeline, DC_DT_ET_RS_OPAQUE, false, 0);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, DC_DT_ET_TSS_DIFFUSE, true, 0);
    unsigned long disabledStage = 1;
    if (m_SecondaryTextureEnabled && m_TexBlocks[1].TextureID != NO_TEXTURE_PLAYBACK)
    {
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        ApplyDetailTable(m_Pipeline, DC_DT_ET_TSS_EMISSIVE, true, 1);
        disabledStage = 2;
    }
    ApplyDetailTable(m_Pipeline, DC_DT_ET_TSS_DISABLE, true, disabledStage);
    return GR_OK;
}

// The material, the optional vertex-colour state, block 0, then the fixed tables.
// Retail: 0x06eb8a40
Genresult DACOM_API CEcEtMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, EC_ET_TSS_EMISSIVE, true, 0);
    ApplyDetailTable(m_Pipeline, EC_ET_TSS_DISABLE, true, 1);
    ApplyDetailTable(m_Pipeline, EC_ET_RS_ADDITIVE, false, 0);
    return GR_OK;
}

// The material first, then the optional vertex-colour state.
// Retail: 0x06eb81e0
Genresult DACOM_API CDetailMapMaterial::Bind(MaterialSubmitContext* context)
{
    m_Pipeline->SetMaterial(&m_Material);
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->SourceVertices;
        if (source != nullptr && source->Diffuse.Base != nullptr)
            m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
    }
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, DETAIL_MAP_TSS_DIFFUSE, true, 0);
    unsigned long disabledStage = 1;
    if (m_DetailSecondStageVerified)
    {
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        ApplyDetailTable(m_Pipeline, DETAIL_MAP_TSS_DETAIL, true, 1);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        float matrix[UV_MATRIX_ELEMENTS] = {};
        matrix[UV_MATRIX_U_SCALE] = m_DetailTileRate0;
        matrix[UV_MATRIX_V_SCALE] = m_DetailTileRate0;
        m_Pipeline->SetTextureStageTransform(1, matrix);
        disabledStage = 2;
    }
    ApplyDetailTable(m_Pipeline, DETAIL_MAP_TSS_DISABLE, true, disabledStage);
    ApplyDetailTable(m_Pipeline, DETAIL_MAP_RS_OPAQUE, false, 0);
    return GR_OK;
}

// m_SecondaryTextureVerified alone selects the optional second stage.
// Retail: 0x06eb5100
Genresult DACOM_API CBtDetailMapMaterial::Bind(MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    ApplyDetailTable(m_Pipeline, BT_DETAIL_RS_OPAQUE, false, 0);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    ApplyDetailTable(m_Pipeline, BT_DETAIL_TSS_DIFFUSE, true, 0);
    unsigned long disabledStage = 1;
    if (m_SecondaryTextureVerified)
    {
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        ApplyDetailTable(m_Pipeline, BT_DETAIL_TSS_DETAIL, true, 1);
        disabledStage = 2;
    }
    ApplyDetailTable(m_Pipeline, BT_DETAIL_TSS_DISABLE, true, disabledStage);
    return GR_OK;
}

// The null material and the two-pass detail classes bind nothing here.
// Retail: 0x06ec9560
Genresult DACOM_API CMaterial::Bind(MaterialSubmitContext* /*context*/)
{
    return GR_OK;
}

// Only the conditional COLORVERTEX reset.
// Retail: 0x06eb1a10
Genresult DACOM_API CMaterial::Teardown(MaterialSubmitContext* context)
{
    if (context != nullptr)
    {
        const RpVertexSrcDesc* source = (context)->SourceVertices;
        if (source != nullptr && source->Diffuse.Base != nullptr)
            m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    }
    return GR_OK;
}

// Retail: 0x06ec9560
Genresult DACOM_API CNullMaterial::Teardown(MaterialSubmitContext* /*context*/)
{
    return GR_OK;
}

// The animated texture-stage reset comes before context is read.
// Retail: 0x06ebda30
Genresult DACOM_API CSinglePassMaterial::Teardown(MaterialSubmitContext* context)
{
    if (m_MatAnim != nullptr)
        m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    return CMaterial::Teardown(context);
}

// All six stage-1 states are reset before context is inspected.
// Retail: 0x06eb50a0
Genresult DACOM_API CBtDetailMapMaterial::Teardown(MaterialSubmitContext* context)
{
    ApplyDetailTable(m_Pipeline, BT_DETAIL_TSS_DISABLE, true, 1);
    return CMaterial::Teardown(context);
}

// The stage-1 table, then three texture-stage resets; the context is ignored.
// Retail: 0x06eb6e80
Genresult DACOM_API CDetailMap2PassMaterial::Teardown(MaterialSubmitContext* /*context*/)
{
    ApplyDetailTable(m_Pipeline, DETAIL_2PASS_TSS_DISABLE, true, 1);
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    return GR_OK;
}

// The stage-1 table, then three texture-stage resets; the context is ignored.
// Retail: 0x06eb98b0
Genresult DACOM_API CIllumDetailMapMaterial::Teardown(MaterialSubmitContext* /*context*/)
{
    ApplyDetailTable(m_Pipeline, ILLUM_DETAIL_TSS_DISABLE, true, 1);
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    return GR_OK;
}

// The stage-1 table, then three texture-stage resets; the context is ignored.
// Retail: 0x06ebb610
Genresult DACOM_API CMasked2DetailMapMaterial::Teardown(MaterialSubmitContext* /*context*/)
{
    ApplyDetailTable(m_Pipeline, MASKED_DETAIL_TSS_DISABLE, true, 1);
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    return GR_OK;
}

// The stage-1 table, then three texture-stage resets; the context is ignored.
// Retail: 0x06eb8170
Genresult DACOM_API CDetailMapMaterial::Teardown(MaterialSubmitContext* /*context*/)
{
    ApplyDetailTable(m_Pipeline, DETAIL_MAP_TSS_DISABLE, true, 1);
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    void NegateTwoPassNormals(const RpVertexSrcDesc* source, unsigned long start,
                              unsigned long count, void* vertices, unsigned long destStride,
                              unsigned long destPosSize)
    {
        // Reads the source normals, not the copied destination.
        uintptr_t destination = (uintptr_t)vertices + destPosSize;
        if ((source->Flags & RP_VERTEX_SRC_INDEXED) != 0)
        {
            const unsigned long* indices = source->Normal.IndexArray + start;
            for (unsigned long index = 0; index < count; ++index)
            {
                const float* normal = (const float*)(
                    (uintptr_t)source->Normal.Base + indices[index] * source->Normal.Stride);
                float* out = (float*)destination;
                out[0] = -normal[0];
                out[1] = -normal[1];
                out[2] = -normal[2];
                destination += destStride;
            }
            return;
        }
        const unsigned long sourceStride = FvfPositionSize(source->SrcFvf) + FvfNormalSize(source->SrcFvf) +
                                           FvfColorSize(source->SrcFvf) + FvfTexSize(source->SrcFvf);
        uintptr_t normalAddress = (uintptr_t)source->Normal.Base + sourceStride * start;
        for (unsigned long index = 0; index < count; ++index)
        {
            const float* normal = (const float*)normalAddress;
            float* out = (float*)destination;
            out[0] = -normal[0];
            out[1] = -normal[1];
            out[2] = -normal[2];
            normalAddress += sourceStride;
            destination += destStride;
        }
    }
} // namespace

// Draw the back faces with reversed normals after the first pass restores the alpha test.
Genresult CSinglePassTwoMaterial::SubmitSecondPass(MaterialSubmitContext* submitContext, unsigned long primType, unsigned long start,
                                            unsigned long count, unsigned long ibStart, unsigned long indexSpan)
{
    const RpVertexSrcDesc* source = submitContext->SourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult locked = manager->LockVertexMemory(source->SrcFvf, count, &lock);
    if (locked < 0)
        return locked;
    const unsigned long destPosSize = FvfPositionSize(lock.Listing.Fvf);
    const unsigned long destStride = destPosSize + FvfNormalSize(lock.Listing.Fvf) +
                                     FvfColorSize(lock.Listing.Fvf) + FvfTexSize(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - destStride * start);
    manager->CopyVertexData(destination, lock.Listing.Fvf,
                           submitContext->SourceVertices, start,
                           count);
    if ((source->SrcFvf & D3DFVF_NORMAL) != 0)
        NegateTwoPassNormals(source, start, count, lock.Vertices, destStride, destPosSize);
    manager->UnlockVertexMemory(&lock);
    int savedCull;
    m_Pipeline->GetRenderState(D3DRS_CULLMODE, &savedCull);
    // CULL_FLIP swaps the clockwise and counter-clockwise cull modes.
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, CULL_FLIP[savedCull]);
    const Genresult result = m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer,
        lock.Listing.BaseVertex, count,
        submitContext->Indices + ibStart,
        indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, savedCull);
    return result;
}

// Constants local to this file.
namespace
{
    // Each two-sided class has its own {-, 1, 3, 2} cull lookup indexed by D3DCULL (1..3). Word
    // zero is never read.
    const unsigned long BT_DETAIL_TWO_CULL_FLIP[4] =
        {0x00006345, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};
    const unsigned long EC_ET_TWO_CULL_FLIP[4] = {0x00656d61, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};
    const unsigned long NEBULA_TWO_CULL_FLIP[4] = {0, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};
} // namespace

// The second pass of BtDetailMapTwo, EcEtTwo and NebulaTwo; no alpha-state scope surrounds
// it.
Genresult CMaterial::SubmitBackFacePass(MaterialSubmitContext* submitContext, unsigned long primType, unsigned long start,
                                       unsigned long count, unsigned long ibStart,
                                       unsigned long indexSpan, const unsigned long* cullFlip)
{
    const RpVertexSrcDesc* source = submitContext->SourceVertices;
    VertexMemoryLock lock;
    const Genresult locked = m_VBMgr->LockVertexMemory(
        source->SrcFvf, count, &lock);
    if (locked < 0)
        return locked;
    source = submitContext->SourceVertices;
    const bool hasNormals = (source->SrcFvf & D3DFVF_NORMAL) != 0;
    const unsigned long destPosSize = FvfPositionSize(lock.Listing.Fvf);
    const unsigned long destStride = destPosSize + FvfNormalSize(lock.Listing.Fvf) +
                                     FvfColorSize(lock.Listing.Fvf) + FvfTexSize(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - destStride * start);
    m_VBMgr->CopyVertexData(
        destination, lock.Listing.Fvf,
        submitContext->SourceVertices, start,
        count);
    if (hasNormals)
    {
        // The descriptor is read again after CopyVertexData.
        source = submitContext->SourceVertices;
        NegateTwoPassNormals(source, start, count, lock.Vertices, destStride, destPosSize);
    }
    m_VBMgr->UnlockVertexMemory(&lock);
    int savedCull;
    m_Pipeline->GetRenderState(D3DRS_CULLMODE, &savedCull);
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, cullFlip[savedCull]);
    const Genresult result = m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer,
        lock.Listing.BaseVertex, count,
        submitContext->Indices + ibStart, indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_CULLMODE, savedCull);
    return result;
}

// Scale the shell and generate fade UVs from the camera direction for non-indexed sources.
Genresult CAtmosphereMaterial::SubmitAtmosphereLock(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                          unsigned long count, unsigned long ibStart, unsigned long indexSpan)
{
    if (m_AtmosphereReady == 0)
        return GR_OK;
    MaterialSubmitContext* submitContext = context;
    const RpVertexSrcDesc* source = submitContext->SourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult locked = manager->LockVertexMemory(source->SrcFvf, count, &lock);
    if (locked < 0)
        return locked;
    const unsigned long destStride = FvfTexSize(lock.Listing.Fvf) + FvfColorSize(lock.Listing.Fvf) +
                                     FvfNormalSize(lock.Listing.Fvf) + FvfPositionSize(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - destStride * start);
    manager->CopyVertexData(destination, lock.Listing.Fvf,
                           submitContext->SourceVertices, start,
                           count);
    const unsigned long texOffset = FvfColorSize(lock.Listing.Fvf) + FvfNormalSize(lock.Listing.Fvf) +
                                    FvfPositionSize(lock.Listing.Fvf);
    uintptr_t destUV = (uintptr_t)lock.Vertices + texOffset;

    Transform scaleTransform;
    std::memset(&scaleTransform, 0, sizeof(scaleTransform));
    scaleTransform.rotation.e[0][0] = m_Scale;
    scaleTransform.rotation.e[1][1] = m_Scale;
    scaleTransform.rotation.e[2][2] = m_Scale;
    Transform temporary;
    const Transform& world = *submitContext->World;
    const Transform& view = *submitContext->View;
    MathEngineCached(s_MathEngine)->MulTransform(temporary, world, scaleTransform);
    const Transform scaledWorld = temporary;
    int viewSpaceLights = 1;
    m_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewSpaceLights);
    if (viewSpaceLights != 0)
    {
        MathEngineCached(s_MathEngine)->MulTransform(temporary, view, scaledWorld);
        const Transform modelview = temporary;
        m_Pipeline->SetModelview(&modelview);
    }
    else
        m_Pipeline->SetWorld(&scaledWorld);

    Vector center = {};
    float radius = 1.0f;
    if (submitContext->MaterialContext != nullptr)
        (static_cast<IEngine*>(submitContext->MaterialContext))->GetInstanceExtent(
            submitContext->Inst, INSTANCE_EXTENT_SUBTREE, &radius, &center);
    const float radiusOverScale = (float)((double)radius / m_Scale);
    MathEngineCached(s_MathEngine)->MulTransform(temporary, view, world);
    const Transform viewWorld = temporary;
    const Vector origin = {};
    Vector camera;
    MathEngineCached(s_MathEngine)->InverseTransform(camera, viewWorld, origin);

    // (X*X + Y*Y) + Z*Z; the double sqrt is compared before rounding to float.
    const double squaredXY = (double)camera.x * camera.x + (double)camera.y * camera.y;
    const double lengthWide = std::sqrt(squaredXY + (double)camera.z * camera.z);
    float length = (float)lengthWide;
    // Only an ordered <= 0 clamps; NaN is kept.
    if (lengthWide <= 0.0)
        length = ATMOSPHERE_EPSILON;
    const double inverseLength = 1.0 / length;
    const Vector direction = {
        (float)((double)camera.x * inverseLength),
        (float)((double)camera.y * inverseLength),
        (float)((double)camera.z * inverseLength)};
    const float threshold = (float)(inverseLength * radius);
    double shell = ((double)m_Scale - 1.0) * radiusOverScale;
    // Same ordered <= 0 clamp; shell stays double.
    if (shell <= 0.0)
        shell = ATMOSPHERE_EPSILON;
    const double distance = (double)length - radius;
    const double factor = distance / (shell + distance);
    const float factorCubed = (float)((factor * factor) * factor);
    double fade = 1.0 - (double)m_Alpha;
    // Unordered skips the scale.
    if ((double)factorCubed < 0.5)
    {
        fade *= factorCubed;
        fade += fade;
    }
    uintptr_t normalAddress = (uintptr_t)source->Normal.Base + start * sizeof(Vector);
    uintptr_t uvCursor = (uintptr_t)(source->Tex[0].Base) + start * UV_SIZE;
    const uintptr_t uvEnd = uvCursor + count * UV_SIZE;
    if ((source->Flags & RP_VERTEX_SRC_INDEXED) == 0)
    {
        while (uvCursor != uvEnd)
        {
            float* out = (float*)destUV;
            out[1] = (float)fade;
            const float* normal = (const float*)normalAddress;
            // Sums Z, then Y, then X, in double precision.
            const double dotZY = (double)direction.z * normal[2] + (double)direction.y * normal[1];
            const double dot = dotZY + (double)direction.x * normal[0];
            // Unordered takes the formula branch.
            if (dot < (double)threshold)
                out[0] = 0.0f;
            else
                out[0] = (float)(((dot - threshold) / (1.0 - threshold)) *
                                             m_FadeOff * factorCubed);
            destUV += destStride;
            uvCursor += UV_SIZE;
            normalAddress += sizeof(Vector);
        }
    }
    manager->UnlockVertexMemory(&lock);
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    int savedZWrite;
    m_Pipeline->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer, lock.Listing.BaseVertex, count,
        submitContext->Indices + ibStart,
        indexSpan, 0);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
    // COLORVERTEX is reset whether or not the mesh has diffuse colours.
    m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

// Only the listing pointer is optional.
// Retail: 0x06eb59a0
Genresult CMaterial::SubmitIndexedListing(MaterialSubmitContext* context,
                                         unsigned long primType, unsigned long start,
                                         unsigned long count, unsigned long ibStart,
                                         unsigned long indexSpan)
{
    if (context->VertexListing == nullptr)
        return GR_GENERIC;
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, context->VertexListing->VertexBuffer,
        context->VertexListing->BaseVertex + start, count,
        context->Indices + ibStart,
        indexSpan, 0);
}

// All dependencies must exist; only a failed lock exits early.
// Retail: 0x06eb59f0
Genresult CMaterial::SubmitCopiedVertices(MaterialSubmitContext* context,
                                         unsigned long primType, unsigned long start,
                                         unsigned long count, unsigned long ibStart,
                                         unsigned long indexSpan)
{
    const RpVertexSrcDesc* source = context->SourceVertices;
    IVertexBufferManager* manager = m_VBMgr;
    VertexMemoryLock lock;
    const Genresult result = manager->LockVertexMemory(source->SrcFvf, count, &lock);
    if (result < 0)
        return result;
    const unsigned long stride = FvfPositionSize(lock.Listing.Fvf) + FvfNormalSize(lock.Listing.Fvf) +
                                 FvfColorSize(lock.Listing.Fvf) + FvfTexSize(lock.Listing.Fvf);
    void* destination = (void*)((uintptr_t)lock.Vertices - stride * start);
    manager->CopyVertexData(destination, lock.Listing.Fvf,
                           context->SourceVertices, start,
                           count);
    manager->UnlockVertexMemory(&lock);
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer, lock.Listing.BaseVertex, count,
        context->Indices + ibStart,
        indexSpan, 0);
}

// Direct draw, then the indexed listing, then the vertex-copy fallback.
Genresult CMaterial::SubmitKernel(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                  unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                  unsigned long flags)
{
    MaterialSubmitContext* submitContext = context;
    Genresult result = GR_GENERIC;
    if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        result = m_RPDraw->DrawIndexedPrimitive(primType, start, count,
            submitContext->IndexScratch->Bias + ibStart, indexSpan);
        if (result >= 0)
            return result;
    }
    result = SubmitIndexedListing(submitContext, primType, start, count, ibStart, indexSpan);
    if (result < 0 && submitContext->SourceVertices != nullptr && count > 0 && indexSpan > 0)
        result = SubmitCopiedVertices(submitContext, primType, start, count, ibStart, indexSpan);
    return result;
}

// The alpha-test scope surrounds the whole SubmitKernel draw.
// Retail: 0x06ebda80
Genresult DACOM_API CSinglePassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long flags)
{
    const bool setAlphaTest = m_AlphaTest != 0 && (flags & MATERIAL_SUBMIT_NO_ALPHA_TEST) == 0;
    int savedAlphaRef;
    int savedAlphaFunc;
    int savedAlphaTest;
    if (setAlphaTest)
    {
        m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
        m_Pipeline->SetRenderState(D3DRS_ALPHAREF, SINGLE_PASS_ALPHA_REFERENCE);
        m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &savedAlphaFunc);
        m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
        m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &savedAlphaTest);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    }
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    if (setAlphaTest)
    {
        m_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
        m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, savedAlphaFunc);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
    }
    return result;
}

// Retail: 0x06eb3b90
Genresult DACOM_API CMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                      unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                      unsigned long flags)
{
    return SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
}

// Retail: 0x06ebcf80
Genresult DACOM_API CNullMaterial::Submit(MaterialSubmitContext* /*context*/, unsigned long /*primType*/, unsigned long /*start*/,
                                          unsigned long /*count*/, unsigned long /*ibStart*/, unsigned long /*indexSpan*/,
                                          unsigned long /*flags*/)
{
    return GR_OK;
}

// Retail: 0x06eb2d40
Genresult DACOM_API CAtmosphereMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long /*flags*/)
{
    return SubmitAtmosphereLock(context, primType, start, count, ibStart, indexSpan);
}

// ZFUNC is LESSEQUAL for the draw; all draw and lock results are discarded.
// Retail: 0x06eba860
Genresult DACOM_API CFLightMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                              unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                              unsigned long flags)
{
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    return GR_OK;
}

// The second pass tests alpha and disables depth writes for its draw.
// Retail: 0x06eb9e40
Genresult DACOM_API CIllumDetailMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    int savedAlphaTest;
    m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &savedAlphaTest);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    ApplyIllumDetailPassState(0);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    if (m_DetailPassCount == 1)
    {
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
        Teardown(nullptr);
        return GR_OK;
    }
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    int savedAlphaRef;
    int savedAlphaFunc;
    int savedZFunc;
    int savedZWrite;
    m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_SECOND_PASS_ALPHA_REFERENCE);
    m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    m_Pipeline->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    ApplyIllumDetailPassState(1);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
    Teardown(nullptr);
    return GR_OK;
}

// The mask passes overlap for alpha values from 2 through 253.
// Retail: 0x06ebbc40
Genresult DACOM_API CMasked2DetailMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                      unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                      unsigned long flags)
{
    int savedAlphaTest;
    m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &savedAlphaTest);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, m_DetailPassCount == 1 ? FALSE : TRUE);
    if (m_DetailPassCount == 1)
    {
        ApplyMaskedDetailPassState(0);
        SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
        Teardown(nullptr);
        return GR_OK;
    }
    int savedAlphaRef;
    int savedAlphaFunc;
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_FIRST_PASS_ALPHA_REFERENCE);
    m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_LESS);
    ApplyMaskedDetailPassState(0);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_SECOND_PASS_ALPHA_REFERENCE);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    ApplyMaskedDetailPassState(1);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
    Teardown(nullptr);
    return GR_OK;
}

// The two-pass path blends over the tiled pass even if the first draw fails.
// Retail: 0x06eb7560
Genresult DACOM_API CDetailMap2PassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    int savedAlphaTest;
    m_Pipeline->GetRenderState(D3DRS_ALPHATESTENABLE, &savedAlphaTest);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, m_DetailPassCount == 1 ? FALSE : TRUE);
    if (m_DetailPassCount == 1)
    {
        ApplyDetailPassState(0);
        SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
        Teardown(nullptr);
        return GR_OK;
    }
    int savedAlphaRef;
    int savedAlphaFunc;
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_FIRST_PASS_ALPHA_REFERENCE);
    m_Pipeline->GetRenderState(D3DRS_ALPHAFUNC, &savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_LESS);
    ApplyDetailPassState(0);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_SECOND_PASS_ALPHA_REFERENCE);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    ApplyDetailPassState(1);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    // The saved states are restored in reverse order.
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, savedAlphaFunc);
    m_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, savedAlphaTest);
    Teardown(nullptr);
    return GR_OK;
}

// A successful first pass and a source descriptor enable the back-face pass.
// Retail: 0x06eb55b0
Genresult DACOM_API CBtDetailMapTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    MaterialSubmitContext* submitContext = context;
    if (result < 0 || submitContext->SourceVertices == nullptr)
        return result;
    return SubmitBackFacePass(submitContext, primType, start, count, ibStart, indexSpan, BT_DETAIL_TWO_CULL_FLIP);
}

// A successful first pass and a source descriptor enable the back-face pass.
// Retail: 0x06eb8d90
Genresult DACOM_API CEcEtTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                             unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                             unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    MaterialSubmitContext* submitContext = context;
    if (result < 0 || submitContext->SourceVertices == nullptr)
        return result;
    return SubmitBackFacePass(submitContext, primType, start, count, ibStart, indexSpan, EC_ET_TWO_CULL_FLIP);
}

// A successful first pass and a source descriptor enable the back-face pass.
// Retail: 0x06ebc970
Genresult DACOM_API CNebulaTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                               unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    MaterialSubmitContext* submitContext = context;
    if (result < 0 || submitContext->SourceVertices == nullptr)
        return result;
    return SubmitBackFacePass(submitContext, primType, start, count, ibStart, indexSpan, NEBULA_TWO_CULL_FLIP);
}

// The first pass restores its alpha scope before the result and mesh tests.
// Retail: 0x06ebdfc0
Genresult DACOM_API CSinglePassTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                   unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                   unsigned long flags)
{
    const Genresult result =
        CSinglePassMaterial::Submit(context, primType, start, count, ibStart, indexSpan, flags);
    MaterialSubmitContext* submitContext = context;
    if (result < 0 || submitContext->SourceVertices == nullptr)
        return result;
    return SubmitSecondPass(submitContext, primType, start, count, ibStart, indexSpan);
}

// Releases first, then copies at most MATERIAL_NAME_SIZE bytes including the terminator.
// Retail: 0x06eb1a50
Genresult DACOM_API CMaterial::SetName(const char* name)
{
    delete[] m_InstanceName;
    m_InstanceName = nullptr;
    if (name == nullptr)
        return GR_OK;
    size_t length = std::strlen(name) + 1;
    if (length > MATERIAL_NAME_SIZE)
        length = MATERIAL_NAME_SIZE;
    char* copy = new char[length];
    m_InstanceName = copy;
    std::strncpy(copy, name, length);
    copy[length - 1] = '\0';
    _strlwr(copy);
    return GR_OK;
}

// Retail: 0x06eb1ac0
Genresult DACOM_API CMaterial::GetName(char* out, unsigned long size)
{
    if (m_InstanceName == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_InstanceName, size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterial::CopyClassName(char* out, unsigned long size)
{
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

// Retail: 0x06eb1b40
Genresult DACOM_API CMaterial::GetPassCount(int* out)
{
    *out = 1;
    return GR_OK;
}

// Retail: 0x06eb6e60
Genresult DACOM_API CDetailMap2PassMaterial::GetPassCount(int* out)
{
    *out = (int)m_DetailPassCount;
    return GR_OK;
}

// Retail: 0x06ec9a50
Genresult DACOM_API CTwoDetailMapMaterial::GetPassCount(int* out)
{
    *out = (int)m_DetailPassCount;
    return GR_OK;
}

// Retail: 0x06eb80b0
Genresult DACOM_API CMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x08 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0); // SinglePass, EcEt and DetailMap
    return GR_OK;
}

// Retail: 0x06ebdfa0
Genresult DACOM_API CSinglePassTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x01 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06ebdfa0
Genresult DACOM_API CEcEtTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x01 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06eb6150
Genresult DACOM_API CDcDtEtMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06eb6150
Genresult DACOM_API CBtDetailMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06eb5590
Genresult DACOM_API CBtDetailMapTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x41 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

// Retail: 0x06eb2b30
Genresult DACOM_API CAtmosphereMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x80 | MATERIAL_RENDER_REBIND | MATERIAL_RENDER_TRANSLUCENT;
    return GR_OK;
}

// Retail: 0x06ebb3e0
Genresult DACOM_API CDetailMap2PassMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48;
    return GR_OK;
}

// Retail: 0x06ebb3e0
Genresult DACOM_API CTwoDetailMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48;
    return GR_OK;
}

// Retail: 0x06eba700
Genresult DACOM_API CFLightMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x08 | MATERIAL_RENDER_TRANSLUCENT; // the alpha flag is ignored
    return GR_OK;
}

// Retail: 0x06eba700
Genresult DACOM_API CNebulaMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x08 | MATERIAL_RENDER_TRANSLUCENT; // the alpha flag is ignored
    return GR_OK;
}

// Retail: 0x06ebc950
Genresult DACOM_API CNebulaTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x01 | MATERIAL_RENDER_TRANSLUCENT;
    return GR_OK;
}

// Retail: 0x06ebcf60
Genresult DACOM_API CNullMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 8;
    return GR_OK;
}

// Retail: 0x06eb1b50
Genresult DACOM_API CMaterial::GetParameterCount(unsigned long* outCount)
{
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

// Retail: 0x06eb1d40
void ShadingPropertyValue::CopyFrom(const ShadingPropertyValue* source)
{
    // Captures the type, then releases before reading the live source payload.
    const unsigned long sourceType = source->Type;
    SetType(sourceType);
    switch (sourceType)
    {
    case MATERIAL_PARAM_VECTOR4:
        Payload3 = source->Payload3;
        [[fallthrough]];
    case MATERIAL_PARAM_VECTOR3:
        Payload2 = source->Payload2;
        Payload1 = source->Payload1;
        [[fallthrough]];
    default:
        Payload0 = source->Payload0;
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
    {
        const char* text = (const char*)(source->Payload0);
        if (Payload0 != 0)
            HeapFree(GetProcessHeap(), 0, (void*)(Payload0));
        Payload0 = 0;
        if (text != nullptr)
        {
            char* copy = (char*)(HeapAlloc(GetProcessHeap(), 0, std::strlen(text) + 1));
            Payload0 = (unsigned long)copy;
            std::strcpy(copy, text);
        }
        break;
    }
    case MATERIAL_PARAM_COMPONENT:
    {
        IDAComponent* component = reinterpret_cast<IDAComponent*>(source->Payload0);
        IDAComponent* previous = reinterpret_cast<IDAComponent*>(Payload0);
        Payload0 = (unsigned long)component;
        if (component != nullptr)
            component->AddRef();
        if (previous != nullptr)
            previous->Release();
        break;
    }
    }
}

// Copy the schema defaults and limits. GetParameterValue reads the live value.
// Retail: 0x06eb1b70
Genresult DACOM_API CMaterial::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    ShadingPropertyRecord* destination = static_cast<ShadingPropertyRecord*>(outDesc);
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    const ShadingPropertyRecord* source = static_cast<const ShadingPropertyRecord*>(base) + index;
    destination->Flags = source->Flags;
    destination->Name = source->Name;
    destination->Description = source->Description;
    destination->Callback = source->Callback;
    destination->Current.CopyFrom(&source->Current);
    destination->Minimum.CopyFrom(&source->Minimum);
    destination->Maximum.CopyFrom(&source->Maximum);
    return GR_OK;
}

// The caller owns any copied string or retained component in the returned value.
Genresult DACOM_API CMaterial::GetParameterValue(unsigned long index, void* outDesc)
{
    ShadingPropertyValue* result = static_cast<ShadingPropertyValue*>(outDesc);
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    ShadingPropertyRecord* entryRecord = static_cast<ShadingPropertyRecord*>(base) + index;
    const unsigned long type = entryRecord->Current.Type;
    if (result->Type != type)
        result->ReleaseOwnedPayload();
    result->Type = type;

    void* target = GetParameterAddress(index);
    if (target == nullptr)
        return GR_GENERIC;

    switch (result->Type)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        result->Payload0 = *(unsigned long*)target;
        break;
    case MATERIAL_PARAM_VECTOR4:
        result->Payload3 = ((unsigned long*)target)[3];
        [[fallthrough]];
    case MATERIAL_PARAM_VECTOR3:
        result->Payload2 = ((unsigned long*)target)[2];
        result->Payload1 = ((unsigned long*)target)[1];
        result->Payload0 = ((unsigned long*)target)[0];
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
    {
        const char* source = *(const char* const*)target;
        if (result->Payload0 != 0)
            HeapFree(GetProcessHeap(), 0, (void*)(result->Payload0));
        result->Payload0 = 0;
        if (source == nullptr)
            break;

        const size_t size = std::strlen(source) + 1;
        char* copy = (char*)(HeapAlloc(GetProcessHeap(), 0, size));
        result->Payload0 = (unsigned long)copy;
        std::strcpy(copy, source);
        break;
    }
    case MATERIAL_PARAM_COMPONENT:
    {
        IDAComponent* component = *static_cast<IDAComponent**>(target);
        IDAComponent* previous = reinterpret_cast<IDAComponent*>(result->Payload0);
        result->Payload0 = (unsigned long)component;
        if (component != nullptr)
            component->AddRef();
        if (previous != nullptr)
            previous->Release();
        break;
    }
    default:
        // Unknown types also copy the first word.
        result->Payload0 = *(unsigned long*)target;
        break;
    }
    return GR_OK;
}

// Once validation succeeds, ignore the result of the virtual store.
Genresult DACOM_API CMaterial::SetParameterValue(unsigned long index, void* value)
{
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (index >= count)
        return GR_GENERIC;

    ShadingPropertyRecord* entryRecord = static_cast<ShadingPropertyRecord*>(base) + index;
    if (!ValueWithinDeclaredRange(index, entryRecord, value))
        return GR_GENERIC;

    StoreParameterValue(index, static_cast<ShadingPropertyRecord*>(base) + index, value);
    return GR_OK;
}

// Each class answers with its own name.
const char* __thiscall CSinglePassMaterial::ClassName() { return "SinglePassMaterial"; }
const char* __thiscall CSinglePassTwoMaterial::ClassName() { return "SinglePassTwoMaterial"; }
const char* __thiscall CDcDtEtMaterial::ClassName() { return "DcDtEt"; }
const char* __thiscall CEcEtMaterial::ClassName() { return "EcEt"; }
const char* __thiscall CEcEtTwoMaterial::ClassName() { return "EcEtTwo"; }
const char* __thiscall CAtmosphereMaterial::ClassName() { return "AtmosphereMaterial"; }
const char* __thiscall CBtDetailMapMaterial::ClassName() { return "BtDetailMapMaterial"; }
const char* __thiscall CBtDetailMapTwoMaterial::ClassName() { return "BtDetailMapTwoMaterial"; }
const char* __thiscall CDetailMap2PassMaterial::ClassName() { return "DetailMap2Dm1Msk2PassMaterial"; }
const char* __thiscall CDetailMapMaterial::ClassName() { return "DetailMapMaterial"; }
const char* __thiscall CIllumDetailMapMaterial::ClassName() { return "IllumDetailMapMaterial"; }
const char* __thiscall CMasked2DetailMapMaterial::ClassName() { return "Masked2DetailMapMaterial"; }
const char* __thiscall CFLightMapMaterial::ClassName() { return "LightMap"; }
const char* __thiscall CNebulaMaterial::ClassName() { return "Nebula"; }
const char* __thiscall CNebulaTwoMaterial::ClassName() { return "NebulaTwo"; }
const char* __thiscall CNullMaterial::ClassName() { return "NullMaterial"; }

// Retail: 0x06eb1a00
Genresult __thiscall CMaterial::InitializeFromDescriptor(void* /*desc*/)
{
    return GR_OK;
}

// Retail: 0x06eb2b10
Genresult __thiscall CAtmosphereMaterial::InitializeFromDescriptor(void* /*desc*/)
{
    m_AtmosphereReady = 1;
    return GR_OK;
}

Genresult __thiscall CMaterial::ApplyInitialRenderStates(void* param1)
{
    return GR_OK;
}

// Acquire each new playback group before releasing its predecessor, then choose the alpha mode.
// Retail: 0x06eb2090
Genresult __thiscall CMaterial::Setup()
{
    void* record; // not cleared before the lookup
    for (unsigned long index = 0; index < m_TexCount; ++index)
    {
        TexBlock* block = &m_TexBlocks[index];
        ITextureLibrary2* library = m_TexLib;
        const int previousID = block->TextureID;
        block->Frame.Handle = 0;
        block->TextureID = NO_TEXTURE_PLAYBACK;
        block->SkipResolve = 1;
        bool suppressNotice = true;
        if (block->Name != nullptr)
        {
            NameKey query;
            query.Name = block->Name;
            query.CRC = DACOM_CRC::GetCRC32(block->Name);
            if (library->FindTextureByCRC(&query, &record) >= 0)
            {
                int frameCount;
                library->GetFrameCount(record, &frameCount);
                block->SkipResolve = frameCount == 1 ? 1 : 0;
                if (library->CreatePlaybackGroup(record, &block->TextureID) >= 0 &&
                    block->SkipResolve != 0)
                {
                    library->GetFrame(block->TextureID, 0, &block->Frame);
                }
                library->ReleaseTextureRecord(record);
            }
            else
            {
                // Compares exactly seven bytes, including the terminator.
                suppressNotice = std::strncmp(block->Name, NO_TEXTURE_NAME, sizeof(NO_TEXTURE_NAME)) == 0;
            }
        }
        if (previousID != NO_TEXTURE_PLAYBACK)
            library->DecRefByID(previousID);
        if (!suppressNotice)
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:texture verify failed: %s: %s",
                  __FILE__, __LINE__, m_InstanceName, m_TexBlocks[index].Name);
    }
    // Only an ordered Opacity < 1 blends; NaN does not.
    m_AlphaBlend = m_Material.Diffuse.a < 1.0f ? 1 : 0;
    m_AlphaTest = 0;
    if (m_AlphaBlend != 0)
        return GR_OK;
    int formatIndex = 0; // the first entry of the format table
    const unsigned long handle = m_TexBlocks[0].Frame.Handle;
    if (handle == 0)
        return GR_OK;
    if (m_Pipeline->GetTextureFormat((void*)handle, &formatIndex) < 0)
        return GR_OK;
    m_AlphaTest = PixelFormatAlphaBits(formatIndex) == 1 ? 1 : 0;
    const bool hasAlpha = (formatIndex >= TEXTURE_FORMAT_DXT1 && formatIndex <= TEXTURE_FORMAT_DXT5) ||
                           PixelFormatHasAlpha(formatIndex) != 0;
    m_AlphaBlend = hasAlpha && m_AlphaTest == 0 ? 1 : 0;
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    bool IsShadingPropertyValueWithinRange(unsigned long valueBits, unsigned long minimumBits,
                                           unsigned long maximumBits)
    {
        // Compare widened bounds against the stored float without rounding the bounds.
        const double value = BitCast<float>(valueBits);
        const double epsilon = FLT_EPSILON;
        const double upper = (double)(BitCast<float>(maximumBits)) + epsilon;
        if (upper <= value)
            return false;
        const double lower = (double)(BitCast<float>(minimumBits)) - epsilon;
        return !(lower >= value);
    }
} // namespace

bool __thiscall CMaterial::ValueWithinDeclaredRange(unsigned long index, void* entry, void* value)
{
    // Require matching value types before checking the declared range.
    const ShadingPropertyRecord* record = static_cast<const ShadingPropertyRecord*>(entry);
    const ShadingPropertyValue* typed = static_cast<const ShadingPropertyValue*>(value);
    if (typed->Type != record->Current.Type)
        return false;

    if (typed->Type == MATERIAL_PARAM_FLOAT)
    {
        return IsShadingPropertyValueWithinRange(typed->Payload0, record->Minimum.Payload0,
                                                 record->Maximum.Payload0);
    }
    if (typed->Type != MATERIAL_PARAM_VECTOR3 && typed->Type != MATERIAL_PARAM_VECTOR4)
        return true;

    const unsigned long componentCount = typed->Type == MATERIAL_PARAM_VECTOR3 ? 3UL : 4UL;
    const unsigned long* valuePayload = &typed->Payload0;
    const unsigned long* minimumPayload = &record->Minimum.Payload0;
    const unsigned long* maximumPayload = &record->Maximum.Payload0;
    for (unsigned long componentIndex = 0; componentIndex < componentCount; ++componentIndex)
    {
        if (!IsShadingPropertyValueWithinRange(valuePayload[componentIndex],
                                               minimumPayload[componentIndex],
                                               maximumPayload[componentIndex]))
        {
            return false;
        }
    }
    return true;
}

// The diffuse and opacity side effects also run when the parameter has no storage.
// Retail: 0x06eb23c0
Genresult __thiscall CMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    const ShadingPropertyValue* typed = static_cast<const ShadingPropertyValue*>(value);
    const ShadingPropertyRecord* record = static_cast<const ShadingPropertyRecord*>(entry);
    void* target = GetParameterAddress(index);
    if (target != nullptr)
    {
        unsigned long* words = (unsigned long*)target;
        switch (typed->Type)
        {
        case MATERIAL_PARAM_VECTOR4:
            words[3] = typed->Payload3;
            [[fallthrough]];
        case MATERIAL_PARAM_VECTOR3:
            words[2] = typed->Payload2;
            words[1] = typed->Payload1;
            [[fallthrough]];
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            words[0] = typed->Payload0;
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            char** textTarget = (char**)target;
            delete[] *textTarget;
            *textTarget = nullptr;
            const char* source = (const char*)(typed->Payload0);
            if (source == nullptr)
                break;

            const size_t size = std::strlen(source) + 1;
            char* copy = new char[size];
            *textTarget = copy;
            // The source is read again after the allocation is stored.
            std::strcpy(copy, (const char*)(typed->Payload0));
            break;
        }
        case MATERIAL_PARAM_COMPONENT:
        {
            IDAComponent** componentTarget = static_cast<IDAComponent**>(target);
            IDAComponent* previous = *componentTarget;
            IDAComponent* component = reinterpret_cast<IDAComponent*>(typed->Payload0);
            *componentTarget = component;
            if (component != nullptr)
                component->AddRef();
            if (previous != nullptr)
                previous->Release();
            break;
        }
        default:
            break;
        }
    }
    if (std::strcmp(record->Name, "Dc") == 0)
    {
        // Copied as stored: the colour may come straight from a material file.
        m_Material.Ambient = m_Material.Diffuse;
    }
    else if (std::strcmp(record->Name, "Oc") == 0)
        ApplyOcFlag();
    return GR_OK;
}

// The shared store, then the flip flags are normalised to 0 / 1.
// Retail: 0x06eb6c40
Genresult __thiscall CDetailMap2PassMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

// The shared store, then the flip flags are normalised to 0 / 1.
// Retail: 0x06eb6c40
Genresult __thiscall CDetailMapMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

// The shared store, then the flip flags are normalised to 0 / 1.
// Retail: 0x06ebb3f0
Genresult __thiscall CTwoDetailMapMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == TWO_DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == TWO_DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

// Retail: 0x06ebc3f0
unsigned long __thiscall CNebulaMaterial::GetParameterTable(void** outBase)
{
    InitializeNebulaPropertySchema();
    if (outBase != nullptr)
        *outBase = s_NebulaPropertySchema;
    return _countof(s_NebulaPropertySchema);
}

// Retail: 0x06eba540
unsigned long __thiscall CFLightMapMaterial::GetParameterTable(void** outBase)
{
    InitializeLightMapPropertySchema();
    if (outBase != nullptr)
        *outBase = s_LightMapPropertySchema;
    return _countof(s_LightMapPropertySchema);
}

// Retail: 0x06eb25c0
unsigned long __thiscall CAtmosphereMaterial::GetParameterTable(void** outBase)
{
    // The schema is built on first use.
    ShadingPropertyRecord* schema = GetAtmospherePropertySchema();
    if (outBase != nullptr)
        *outBase = schema;
    return _countof(s_AtmospherePropertySchema);
}

// Retail: 0x06ebd410
unsigned long __thiscall CSinglePassMaterial::GetParameterTable(void** outBase)
{
    ShadingPropertyRecord* schema = GetSinglePassPropertySchema();
    if (outBase != nullptr)
        *outBase = schema;
    return _countof(s_SinglePassPropertySchema);
}

// Retail: 0x06eb8770
unsigned long __thiscall CEcEtMaterial::GetParameterTable(void** outBase)
{
    ShadingPropertyRecord* schema = GetEcEtPropertySchema();
    if (outBase != nullptr)
        *outBase = schema;
    return _countof(s_EcEtPropertySchema);
}

// Retail: 0x06eb5db0
unsigned long __thiscall CDcDtEtMaterial::GetParameterTable(void** outBase)
{
    ShadingPropertyRecord* schema = GetDcDtEtPropertySchema();
    if (outBase != nullptr)
        *outBase = schema;
    return _countof(s_DcDtEtPropertySchema);
}

// Retail: 0x06eb4990
unsigned long __thiscall CBtDetailMapMaterial::GetParameterTable(void** outBase)
{
    InitializeBtDetailPropertySchema();
    if (outBase != nullptr)
        *outBase = s_BtDetailPropertySchema;
    return _countof(s_BtDetailPropertySchema);
}

// Retail: 0x06eb7ce0
unsigned long __thiscall CDetailMapMaterial::GetParameterTable(void** outBase)
{
    InitializeDetailMapPropertySchema();
    if (outBase != nullptr)
        *outBase = s_DetailMapPropertySchema;
    return _countof(s_DetailMapPropertySchema);
}

// Retail: 0x06eb67c0
unsigned long __thiscall CDetailMap2PassMaterial::GetParameterTable(void** outBase)
{
    InitializeDetail2PassPropertySchema();
    if (outBase != nullptr)
        *outBase = s_Detail2PassPropertySchema;
    return _countof(s_Detail2PassPropertySchema);
}

// Retail: 0x06eb93c0
unsigned long __thiscall CIllumDetailMapMaterial::GetParameterTable(void** outBase)
{
    InitializeIllumDetailPropertySchema();
    if (outBase != nullptr)
        *outBase = s_IllumDetailPropertySchema;
    return _countof(s_IllumDetailPropertySchema);
}

// Retail: 0x06ebae00
unsigned long __thiscall CMasked2DetailMapMaterial::GetParameterTable(void** outBase)
{
    InitializeMaskedDetailPropertySchema();
    if (outBase != nullptr)
        *outBase = s_MaskedDetailPropertySchema;
    return _countof(s_MaskedDetailPropertySchema);
}

// Retail: 0x06eb3da0
unsigned long __thiscall CNullMaterial::GetParameterTable(void** outBase)
{
    // The null material has no properties.
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

// Retail: 0x06eb1a00
void* __thiscall CNullMaterial::GetParameterAddress(unsigned long /*index*/)
{
    return nullptr;
}

// Retail: 0x06ebc5a0
void* __thiscall CNebulaMaterial::GetParameterAddress(unsigned long index)
{
    // The fields of the texture block, not of the material itself.
    switch (index)
    {
    case NEBULA_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case NEBULA_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case NEBULA_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case NEBULA_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    default: return nullptr;
    }
}

// Retail: 0x06ebc5a0
void* __thiscall CFLightMapMaterial::GetParameterAddress(unsigned long index)
{
    // The fields of the texture block, not of the material itself.
    switch (index)
    {
    case NEBULA_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case NEBULA_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case NEBULA_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case NEBULA_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    default: return nullptr;
    }
}

// Retail: 0x06eb2a90
void* __thiscall CAtmosphereMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case ATMOSPHERE_AMBIENT:
        return &m_Material.Ambient;
    case ATMOSPHERE_DIFFUSE:
        return &m_Material.Diffuse;
    case ATMOSPHERE_FADE_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case ATMOSPHERE_FADE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case ATMOSPHERE_FADE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case ATMOSPHERE_FADE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    case ATMOSPHERE_FADE_OFF:
        return &m_FadeOff;
    case ATMOSPHERE_ALPHA:
        return &m_Alpha;
    case ATMOSPHERE_SCALE:
        return &m_Scale;
    default:
        return nullptr;
    }
}

// Retail: 0x06eb89e0
void* __thiscall CEcEtMaterial::GetParameterAddress(unsigned long index)
{
    // The five records address the emissive colour and the single Et texture block.
    switch (index)
    {
    case EC_ET_EMISSIVE:
        return &m_Material.Emissive;
    case EC_ET_EMISSIVE_TEXTURE_NAME:
        return (char**)(&m_TexBlocks[0].Name);
    case EC_ET_EMISSIVE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case EC_ET_EMISSIVE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case EC_ET_EMISSIVE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    default:
        return nullptr;
    }
}

// Retail: 0x06eb60b0
void* __thiscall CDcDtEtMaterial::GetParameterAddress(unsigned long index)
{
    // Dc, then the diffuse and emissive texture blocks.
    switch (index)
    {
    case DC_DT_ET_DIFFUSE:
        return &m_Material.Diffuse;
    case DC_DT_ET_DIFFUSE_TEXTURE_NAME:
        return (char**)(&m_TexBlocks[0].Name);
    case DC_DT_ET_DIFFUSE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    case DC_DT_ET_EMISSIVE_TEXTURE_NAME:
        return (char**)(&m_TexBlocks[1].Name);
    case DC_DT_ET_EMISSIVE_TEXTURE_WRAP:
        return &m_TexBlocks[1].Flags;
    case DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[1].AddressU;
    case DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[1].AddressV;
    default:
        return nullptr;
    }
}

// Retail: 0x06eb4fd0
void* __thiscall CBtDetailMapMaterial::GetParameterAddress(unsigned long index)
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
    default: return nullptr;
    }
}

// Retail: 0x06eb6b80
void* __thiscall CDetailMap2PassMaterial::GetParameterAddress(unsigned long index)
{
    // The same body as CDetailMapMaterial's.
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
    default: return nullptr;
    }
}

// Retail: 0x06eb6b80
void* __thiscall CDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    // The same body as CDetailMap2PassMaterial's.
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
    default: return nullptr;
    }
}

// Retail: 0x06ebb2e0
void* __thiscall CTwoDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    // All 18 targets, including the distinct third texture block.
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
        return nullptr;
    }
}

// Retail: 0x06ebd770
void* __thiscall CSinglePassMaterial::GetParameterAddress(unsigned long index)
{
    // Ten SinglePass targets; an out-of-range index returns null.
    switch (index)
    {
    case SINGLE_PASS_AMBIENT:
        return &m_Material.Ambient;
    case SINGLE_PASS_DIFFUSE:
        return &m_Material.Diffuse;
    case SINGLE_PASS_EMISSIVE:
        return &m_Material.Emissive;
    case SINGLE_PASS_SPECULAR:
        return &m_Material.Specular;
    case SINGLE_PASS_SPECULAR_POWER:
        return &m_Material.Power;
    case SINGLE_PASS_OPACITY:
        return &m_Material.Diffuse.a;
    case SINGLE_PASS_TEXTURE_NAME:
        return (char**)(&m_TexBlocks[0].Name);
    case SINGLE_PASS_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case SINGLE_PASS_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case SINGLE_PASS_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    default:
        return nullptr;
    }
}

// Run by StoreParameterValue after a store to "Oc".
void CMaterial::ApplyOcFlag()
{
    const bool opacityBlend = (m_Material.Diffuse.a < 1.0f);
    m_AlphaBlend = opacityBlend ? 1 : 0;
    m_AlphaTest = 0;
    if (opacityBlend)
        return;
    const unsigned long handle = m_TexBlocks[0].Frame.Handle;
    if (handle == 0)
        return;
    // Starts at the first format table entry; GetTextureFormat overwrites it.
    int formatIndex = 0;
    const Genresult result = m_Pipeline->GetTextureFormat((void*)handle, &formatIndex);
    if (result < 0)
        return;
    m_AlphaTest = (PixelFormatAlphaBits(formatIndex) == 1) ? 1 : 0;
    const bool dxtRange =
        (formatIndex >= TEXTURE_FORMAT_DXT1 && formatIndex <= TEXTURE_FORMAT_DXT5);
    const bool hasAlpha = dxtRange || (PixelFormatHasAlpha(formatIndex) != 0);
    if (hasAlpha && m_AlphaTest == 0)
        m_AlphaBlend = 1;
    else
        m_AlphaBlend = 0;
}
