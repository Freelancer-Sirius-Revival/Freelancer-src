// CSinglePassMaterial: one texture times the light, with the UV animation of the material.
// CSinglePassTwoMaterial also draws the back faces.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "MaterialLibrary.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

#include <optional>

// Constants local to this file.
namespace
{
    // A pixel is drawn when its alpha is above this.
    constexpr unsigned long SINGLE_PASS_ALPHA_REFERENCE = 0x80;

    // In the order of SinglePassParam.
    const ShadingPropertyRecord SINGLE_PASS_PARAMETERS[] = {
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
    };

    // Draws only the pixels above SINGLE_PASS_ALPHA_REFERENCE until the end of the scope, when enabled.
    class AlphaTestScope
    {
    public:
        AlphaTestScope(IRenderPipeline* pipeline, bool enabled)
        {
            if (!enabled)
                return;
            m_Reference.emplace(pipeline, D3DRS_ALPHAREF, SINGLE_PASS_ALPHA_REFERENCE);
            m_Function.emplace(pipeline, D3DRS_ALPHAFUNC, D3DCMP_GREATER);
            m_Enable.emplace(pipeline, D3DRS_ALPHATESTENABLE, TRUE);
        }

    private:
        std::optional<SavedRenderState> m_Reference;
        std::optional<SavedRenderState> m_Function;
        std::optional<SavedRenderState> m_Enable;
    };
} // namespace

CSinglePassMaterial::CSinglePassMaterial() : m_MatAnim(nullptr) {}

// Retail: 0x06ebe490
CSinglePassMaterial::~CSinglePassMaterial() noexcept(false)
{
    if (m_MatAnim != nullptr)
        m_MatAnim->Release();
}

// Retail: 0x06ebd810
Genresult DACOM_API CSinglePassMaterial::ApplyVerify(void const* /*context*/, float /*extra*/)
{
    IMatAnimLibrary* animationLibrary = nullptr;
    const Genresult queryResult = m_Pipeline->QueryInterface(IID_IMatAnimLibrary, (void**)&animationLibrary);
    if (queryResult >= 0)
    {
        NameKey const query = MakeNameKey(m_InstanceName);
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

// Retail: 0x06ebd8b0
Genresult DACOM_API CSinglePassMaterial::Bind(MaterialSubmitContext const* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, m_AlphaBlend ? RS_LIT_BLEND : RS_LIT_OPAQUE);
    if (m_MatAnim == nullptr)
        return GR_OK;

    float matrix[UV_MATRIX_ELEMENTS];
    IImaInstance* instance = m_MatAnim;
    if (instance->FillUVMatrix(matrix))
    {
        m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        m_Pipeline->SetTextureStageTransform(0, matrix);
    }
    return GR_OK;
}

// Retail: 0x06ebda30
Genresult DACOM_API CSinglePassMaterial::Teardown(MaterialSubmitContext const* context)
{
    if (m_MatAnim != nullptr)
        m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    return CMaterial::Teardown(context);
}

// Retail: 0x06ebda80
Genresult DACOM_API CSinglePassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long flags)
{
    const AlphaTestScope alphaTest(m_Pipeline, m_AlphaTest && (flags & MATERIAL_SUBMIT_NO_ALPHA_TEST) == 0);
    return SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
}

const char* __thiscall CSinglePassMaterial::ClassName() { return "SinglePassMaterial"; }

// Retail: 0x06ebd410
unsigned long __thiscall CSinglePassMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(SINGLE_PASS_PARAMETERS, outBase);
}

// Retail: 0x06ebd770
MaterialParamTarget __thiscall CSinglePassMaterial::GetParameterAddress(unsigned long index)
{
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
        return &m_TexBlocks[0].Name;
    case SINGLE_PASS_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case SINGLE_PASS_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case SINGLE_PASS_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    default:
        return {};
    }
}

// The alpha test applies to both sides, so the back side has the holes of the texture too.
// Retail: 0x06ebdfc0
Genresult DACOM_API CSinglePassTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                   unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                   unsigned long flags)
{
    const AlphaTestScope alphaTest(m_Pipeline, m_AlphaTest && (flags & MATERIAL_SUBMIT_NO_ALPHA_TEST) == 0);
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    return SubmitBackFacePass(result, context, primType, start, count, ibStart, indexSpan);
}

// Retail: 0x06ebdfa0
Genresult DACOM_API CSinglePassTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = MATERIAL_RENDER_NO_LISTING_REUSE | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

const char* __thiscall CSinglePassTwoMaterial::ClassName() { return "SinglePassTwoMaterial"; }
