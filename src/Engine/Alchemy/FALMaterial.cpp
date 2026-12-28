// Retail: alchemy.dll, ALMaterial.

#include "FALMaterial.h"

#include "Alchemy.h"
#include "Shared.h"

namespace AlchemyImpl
{
    // Constants and variables local to this file.
    namespace
    {
        // The bin of translucent materials.
        constexpr unsigned long TRANSLUCENT_BATCH_BIN = 1;

        CFALMaterial s_DefaultMaterial;
    } // namespace

    // ---- CFALBatchedMaterialFacet ----

    // Retail: 0x06203440
    Genresult DACOM_API CFALBatchedMaterialFacet::QueryInterface(const char* iid, void** out)
    {
        return m_Outer->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CFALBatchedMaterialFacet::AddRef()
    {
        return m_Outer->AddRef();
    }

    unsigned long DACOM_API CFALBatchedMaterialFacet::Release()
    {
        return m_Outer->Release();
    }

    // Retail: 0x062032a0
    Genresult DACOM_API CFALBatchedMaterialFacet::CreateInnerMaterial(char const*)
    {
        return GR_GENERIC;
    }

    // Retail: 0x062032b0
    Genresult DACOM_API CFALBatchedMaterialFacet::SetBatchBin(unsigned long)
    {
        return GR_GENERIC;
    }

    // Retail: 0x062032c0
    Genresult DACOM_API CFALBatchedMaterialFacet::GetBatchBin(unsigned long* out)
    {
        *out = TRANSLUCENT_BATCH_BIN;
        return GR_OK;
    }

    // Retail: 0x06203300
    Genresult DACOM_API CFALBatchedMaterialFacet::Bind(MaterialSubmitContext const*)
    {
        return CFALMaterial::ApplyDefaultRenderPipelineState();
    }

    // Retail: 0x06203310
    Genresult DACOM_API CFALBatchedMaterialFacet::Teardown(MaterialSubmitContext const*)
    {
        return GR_OK;
    }

    // Accepts the geometry without drawing it. The material itself refuses it.
    // Retail: 0x062032f0
    Genresult DACOM_API CFALBatchedMaterialFacet::Submit(MaterialSubmitContext*, unsigned long,
                                                        unsigned long, unsigned long, unsigned long,
                                                        unsigned long, unsigned long)
    {
        return GR_OK;
    }

    // ---- CFALMaterial ----

    // Retail: 0x06203350
    IDAComponent* CFALMaterial::FindInterface(const char* iid)
    {
        if (Iids::EqualNoNullTest(iid, IID_IBatchedMaterial))
            return &m_Facet;
        if (Iids::EqualNoNullTest(iid, IID_IMaterial))
            return this;
        return nullptr;
    }

    // Retail: 0x062031d0
    Genresult DACOM_API CFALMaterial::Initialize(IDAComponent* /*outer*/)
    {
        return GR_OK;
    }

    // Retail: 0x062031e0
    Genresult DACOM_API CFALMaterial::LoadFromFileSystem(IFileSystem* /*fileSystem*/)
    {
        return GR_OK;
    }

    // Retail: 0x062031f0
    Genresult DACOM_API CFALMaterial::SaveProperties(IFileSystem* /*fileSystem*/)
    {
        return GR_OK;
    }

    // Retail: 0x06203200
    Genresult DACOM_API CFALMaterial::ApplyVerify(void* /*context*/, float /*extra*/)
    {
        return GR_OK;
    }

    // Retail: 0x06203210
    Genresult DACOM_API CFALMaterial::ResolveTextures(float /*delta*/)
    {
        return GR_OK;
    }

    // Retail: 0x06203320
    Genresult DACOM_API CFALMaterial::Bind(MaterialSubmitContext* /*context*/)
    {
        return ApplyDefaultRenderPipelineState();
    }

    // Retail: 0x06203330
    Genresult DACOM_API CFALMaterial::Teardown(MaterialSubmitContext* /*context*/)
    {
        return GR_OK;
    }

    // Retail: 0x062032e0
    Genresult DACOM_API CFALMaterial::Submit(MaterialSubmitContext* /*context*/, unsigned long /*primType*/,
                                            unsigned long /*start*/, unsigned long /*count*/,
                                            unsigned long /*ibStart*/, unsigned long /*indexSpan*/,
                                            unsigned long /*flags*/)
    {
        return GR_GENERIC;
    }

    // Retail: 0x06203220
    Genresult DACOM_API CFALMaterial::SetName(const char* /*name*/)
    {
        return GR_GENERIC;
    }

    // Retail: 0x06203230
    Genresult DACOM_API CFALMaterial::GetName(char* /*out*/, unsigned long /*size*/) const
    {
        return GR_GENERIC;
    }

    // Retail: 0x06203240
    Genresult DACOM_API CFALMaterial::CopyClassName(char* /*out*/, unsigned long /*size*/)
    {
        return GR_GENERIC;
    }

    // Retail: 0x06203250
    Genresult DACOM_API CFALMaterial::GetPassCount(unsigned long* out)
    {
        *out = 1;
        return GR_OK;
    }

    // Retail: 0x062032d0
    Genresult DACOM_API CFALMaterial::GetRenderFlags(unsigned long* out)
    {
        *out = MATERIAL_RENDER_TRANSLUCENT;
        return GR_OK;
    }

    // Retail: 0x06203260
    Genresult DACOM_API CFALMaterial::GetParameterCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // Retail: 0x06203270
    Genresult DACOM_API CFALMaterial::GetParameterDescriptor(unsigned long /*index*/, ShadingPropertyRecord* /*outDesc*/) const
    {
        return GR_GENERIC;
    }

    // Retail: 0x06203280
    Genresult DACOM_API CFALMaterial::GetParameterValue(unsigned long /*index*/,
                                                        ShadingPropertyValue* /*outDesc*/) const
    {
        return GR_GENERIC;
    }

    // Retail: 0x06203290
    Genresult DACOM_API CFALMaterial::SetParameterValue(unsigned long /*index*/, const ShadingPropertyValue* /*value*/)
    {
        return GR_GENERIC;
    }

    // Retail: 0x06203340
    const char* __thiscall CFALMaterial::GetClassName()
    {
        return "ALMaterial";
    }

    Genresult CFALMaterial::ApplyDefaultRenderPipelineState()
    {
        ApplyParticleDrawRenderState();
        return GR_OK;
    }

} // namespace AlchemyImpl
